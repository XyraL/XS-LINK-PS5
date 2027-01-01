/* Pretend routers on this computer, at 127.0.0.2 and 127.0.0.3. No real one is ever asked. */
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <sys/socket.h>
#include <unistd.h>

#include "../link/xl_router.h"
#include "xl_test.h"

enum { upnp_port = 38780, http_port = 38781, pmp_port = 38782, game_port = 38600, most_maps = 4 };

typedef struct pretend {
    const char *outside;  /* the address on the internet */
    const char *location; /* or the usual one */
    const char *answer;   /* in place of the description */
    const char *services; /* or the usual one */
    int is_silent;        /* no UPnP */
    int has_pmp;
    int is_chunked;
    int has_no_length;
    int stays_open;   /* does not end the connection */
    int pieces;       /* bytes at once, or 0 for all */
    int only_lasting; /* error 725 for anything else */
    int taken;        /* so many ports are in use by others */
    int refuses;
    int is_deaf; /* takes what it is told and does not answer */
    uint8_t pmp_outside[4];
    int pmp_result;
    int pmp_gives;

    int search;
    int http;
    int pmp;
    int line;
    char in[4096];
    int in_size;
    char out[90000];
    int out_size;
    int out_sent;

    int port; /* that is open, or 0 */
    int inside;
    int lease;
    char client[32];
    int adds;
    int deletes;
    int searches;
    int strange; /* requests that are not as they should be */
} pretend;

static pretend fake;
static xl_router router;
static uint64_t now;

static int open_fake(int type, const char *ip, int port) {
    struct sockaddr_in place;
    const int yes = 1;
    const int handle = socket(AF_INET, type, 0);
    memset(&place, 0, sizeof place);
    place.sin_family = AF_INET;
    place.sin_port = htons((uint16_t)port);
    inet_pton(AF_INET, ip, &place.sin_addr);
    setsockopt(handle, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    CHECK(bind(handle, (struct sockaddr *)&place, sizeof place) == 0);
    fcntl(handle, F_SETFL, O_NONBLOCK);
    if (type == SOCK_STREAM) {
        CHECK(listen(handle, 4) == 0);
    }
    return handle;
}

static void begin(void) {
    memset(&fake, 0, sizeof fake);
    fake.outside = "203.0.113.7";
    fake.search = open_fake(SOCK_DGRAM, "127.0.0.2", upnp_port);
    fake.http = open_fake(SOCK_STREAM, "127.0.0.2", http_port);
    fake.pmp = open_fake(SOCK_DGRAM, "127.0.0.3", pmp_port);
    fake.line = -1;
}

static void end(void) {
    xl_router_stop(&router);
    CHECK(router.state == XL_ROUTER_OFF && !router.socket.is_open && !router.line.is_open);
    close(fake.search);
    close(fake.http);
    close(fake.pmp);
    if (fake.line >= 0) {
        close(fake.line);
    }
}

static const char *const usual_services =
    "<serviceList><service><serviceType>urn:schemas-upnp-org:service:Layer3Forwarding:1</serviceType>"
    "<controlURL>/no</controlURL></service></serviceList><deviceList><device><serviceList><service>\r\n"
    "  <serviceType>urn:schemas-upnp-org:service:WANIPConnection:1</serviceType>\r\n"
    "  <serviceId>urn:upnp-org:serviceId:WANIPConn1</serviceId>\r\n  "
    "<controlURL>/ctl/IPConn?a=1&amp;b=2</controlURL>\r\n"
    "  <eventSubURL>/evt/IPConn</eventSubURL>\r\n</service></serviceList></device></deviceList>";

static void answer(const char *status, const char *body) {
    char *const out = fake.out;
    const size_t room = sizeof fake.out;
    const int size = (int)strlen(body);
    int at = snprintf(out, room, "HTTP/1.1 %s\r\nServer: Pretend\r\nContent-Type: text/xml\r\n", status);
    if (fake.is_chunked) {
        at += snprintf(out + at, room - (size_t)at, "transfer-encoding: Chunked\r\n\r\n");
        for (int from = 0; from < size;) {
            const int part = size - from > 77 ? 77 : size - from;
            at += snprintf(out + at, room - (size_t)at, "%X;x=y\r\n%.*s\r\n", (unsigned)part, part, body + from);
            from += part;
        }
        at += snprintf(out + at, room - (size_t)at, "0\r\n\r\n");
    } else if (fake.has_no_length) {
        at += snprintf(out + at, room - (size_t)at, "\r\n%s", body);
    } else {
        at += snprintf(out + at, room - (size_t)at, "CONTENT-LENGTH: %d\r\n\r\n%s", size, body);
    }
    fake.out_size = at;
    fake.out_sent = 0;
}

static int number_in(const char *name) {
    char tag[64];
    snprintf(tag, sizeof tag, "<%s>", name);
    const char *const at = strstr(fake.in, tag);
    return at ? atoi(at + strlen(tag)) : -1;
}

static void answer_error(int error) {
    char body[400];
    snprintf(body, sizeof body,
             "<s:Envelope><s:Body><s:Fault><faultcode>s:Client</faultcode><detail><UPnPError "
             "xmlns=\"urn:schemas-upnp-org:control-1-0\"><errorCode>%d</errorCode></UPnPError></detail></s:Fault></"
             "s:Body></s:Envelope>",
             error);
    answer("500 Internal Server Error", body);
}

static void obey(void) {
    char body[70000];
    const char *const text = strstr(fake.in, "\r\n\r\n") + 4;
    const char *const length = strstr(fake.in, "Content-Length: ");
    fake.strange += strstr(fake.in, "\r\nHost: 127.0.0.2:38781\r\n") == 0;
    if (strncmp(fake.in, "GET ", 4) == 0) {
        fake.strange += strncmp(fake.in, "GET /root.xml HTTP/1.1\r\n", 24) != 0 && !fake.location;
        snprintf(body, sizeof body, "%s", fake.answer ? fake.answer : "");
        if (!fake.answer) {
            snprintf(body, sizeof body, "<?xml version=\"1.0\"?><root><device>%s</device></root>",
                     fake.services ? fake.services : usual_services);
        }
        answer("200 OK", body);
        return;
    }
    fake.strange += !length || atoi(length + 16) != (int)strlen(text);
    fake.strange += strstr(fake.in, "#") == 0 || strstr(fake.in, "xmlns:u=\"urn:schemas-upnp-org:service:WAN") == 0;
    fake.strange += !fake.services && strncmp(fake.in, "POST /ctl/IPConn?a=1&b=2 HTTP/1.1\r\n", 35) != 0;
    if (strstr(fake.in, "#GetExternalIPAddress\"")) {
        snprintf(body, sizeof body,
                 "<s:Envelope><s:Body><u:GetExternalIPAddressResponse><NewExternalIPAddress xmlns:dt=\"x\"> %s "
                 "</NewExternalIPAddress></u:GetExternalIPAddressResponse></s:Body></s:Envelope>",
                 fake.outside);
        answer("200 OK", body);
    } else if (strstr(fake.in, "#AddPortMapping\"")) {
        const int port = number_in("NewExternalPort");
        fake.adds++;
        fake.strange += strstr(text, "<NewProtocol>UDP</NewProtocol>") == 0 || number_in("NewEnabled") != 1;
        if (fake.refuses) {
            answer_error(606);
        } else if (port < game_port + fake.taken) {
            answer_error(718);
        } else if (fake.only_lasting && number_in("NewLeaseDuration") != 0) {
            answer_error(725);
        } else {
            const char *const client = strstr(text, "<NewInternalClient>");
            fake.port = port;
            fake.inside = number_in("NewInternalPort");
            fake.lease = number_in("NewLeaseDuration");
            snprintf(fake.client, sizeof fake.client, "%.*s", client ? (int)strcspn(client + 19, "<") : 0,
                     client ? client + 19 : "");
            if (!fake.is_deaf) {
                answer("200 OK", "<s:Envelope><s:Body><u:AddPortMappingResponse/></s:Body></s:Envelope>");
            }
        }
    } else if (strstr(fake.in, "#DeletePortMapping\"")) {
        fake.deletes++;
        fake.port = number_in("NewExternalPort") == fake.port ? 0 : fake.port;
        answer("200 OK", "<s:Envelope/>");
    } else {
        fake.strange++;
    }
}

static void step_search(void) {
    char text[700];
    struct sockaddr_in from;
    socklen_t size = sizeof from;
    const ssize_t got = recvfrom(fake.search, text, sizeof text - 1, 0, (struct sockaddr *)&from, &size);
    if (got <= 0) {
        return;
    }
    text[got] = '\0';
    fake.searches++;
    fake.strange += strncmp(text, "M-SEARCH * HTTP/1.1\r\n", 21) != 0 || strcmp(text + got - 4, "\r\n\r\n") != 0;
    if (!fake.is_silent && strstr(text, "InternetGatewayDevice:1")) {
        snprintf(text, sizeof text,
                 "HTTP/1.1 200 OK\r\nCACHE-CONTROL: max-age=120\r\nST: "
                 "urn:schemas-upnp-org:device:InternetGatewayDevice:1\r\n"
                 "location:%s\r\nEXT:\r\n\r\n",
                 fake.location ? fake.location : " http://127.0.0.2:38781/root.xml ");
        sendto(fake.search, text, strlen(text), 0, (struct sockaddr *)&from, size);
    }
}

static void step_http(void) {
    if (fake.line < 0) {
        fake.line = accept(fake.http, 0, 0);
        if (fake.line < 0) {
            return;
        }
        fcntl(fake.line, F_SETFL, O_NONBLOCK);
        fake.in_size = fake.out_size = fake.out_sent = 0;
    }
    const ssize_t got = recv(fake.line, fake.in + fake.in_size, sizeof fake.in - 1 - (size_t)fake.in_size, 0);
    if (got > 0) {
        fake.in_size += (int)got;
        fake.in[fake.in_size] = '\0';
        const char *const text = strstr(fake.in, "\r\n\r\n");
        const char *const length = strstr(fake.in, "Content-Length: ");
        if (text && (!length || (int)strlen(text + 4) >= atoi(length + 16))) {
            obey();
        }
    }
    if (fake.out_sent < fake.out_size) {
        const int rest = fake.out_size - fake.out_sent;
        const ssize_t sent = send(fake.line, fake.out + fake.out_sent,
                                  (size_t)(fake.pieces && rest > fake.pieces ? fake.pieces : rest), MSG_NOSIGNAL);
        fake.out_sent += sent > 0 ? (int)sent : 0;
    }
    if (got == 0 || (fake.out_size > 0 && fake.out_sent == fake.out_size && !fake.stays_open)) {
        close(fake.line);
        fake.line = -1;
    }
}

static void step_pmp(void) {
    uint8_t in[32];
    uint8_t out[16] = {0};
    struct sockaddr_in from;
    socklen_t size = sizeof from;
    const ssize_t got = recvfrom(fake.pmp, in, sizeof in, 0, (struct sockaddr *)&from, &size);
    if (got <= 0 || !fake.has_pmp) {
        return;
    }
    out[1] = (uint8_t)(128 + in[1]);
    out[3] = (uint8_t)fake.pmp_result;
    if (got == 2) {
        memcpy(out + 8, fake.pmp_outside, 4);
        sendto(fake.pmp, out, 12, 0, (struct sockaddr *)&from, size);
        return;
    }
    const int lease = (in[10] << 8) | in[11];
    const int wanted = (in[6] << 8) | in[7];
    const int given = fake.pmp_gives ? fake.pmp_gives : wanted;
    fake.strange += got != 12 || in[1] != 1;
    fake.adds += lease > 0;
    fake.deletes += lease == 0;
    fake.port = lease > 0 ? given : 0;
    fake.inside = (in[4] << 8) | in[5];
    fake.lease = lease;
    memcpy(out + 8, in + 4, 2);
    out[10] = (uint8_t)(given >> 8);
    out[11] = (uint8_t)given;
    sendto(fake.pmp, out, 16, 0, (struct sockaddr *)&from, size);
}

/* A hundredth of a second each time, or a longer one for what waits. */
static int run_until(xl_router_state state, int milliseconds) {
    const uint64_t over = now + (uint64_t)milliseconds;
    while (now < over) {
        for (int i = 0; i < 3; i++) {
            step_search();
            step_http();
            step_pmp();
        }
        xl_router_update(&router, now);
        now += 10;
        if (router.state == state) {
            return 1;
        }
    }
    return 0;
}

static void ask(void) {
    const xl_router_places places = {
        {{127, 0, 0, 1}, 0}, {{127, 0, 0, 2}, upnp_port}, {{{127, 0, 0, 9}, pmp_port}, {{127, 0, 0, 3}, pmp_port}}};
    now += 100000;
    xl_router_open_at(&router, game_port, &places, now);
}

static int is_outside(int a, int b, int c, int d, int port) {
    const xl_address *const o = &router.outside;
    return o->ip[0] == a && o->ip[1] == b && o->ip[2] == c && o->ip[3] == d && o->port == port;
}

static void opens_and_closes(void) {
    begin();
    ask();
    CHECK(router.state == XL_ROUTER_ASKING);
    CHECK(run_until(XL_ROUTER_OPEN, 3000));
    CHECK(is_outside(203, 0, 113, 7, game_port) && router.problem == XL_ROUTER_FINE);
    CHECK(fake.port == game_port && fake.inside == game_port && fake.lease == 3600);
    CHECK(strcmp(fake.client, "127.0.0.1") == 0);
    /* It is asked again before the hour is over, and stays open all the time. */
    for (int i = 0; i < 3; i++) {
        now += 1800000;
        fake.port = 0;
        CHECK(!run_until(XL_ROUTER_ASKING, 1500));
        CHECK(router.state == XL_ROUTER_OPEN && fake.port == game_port && fake.adds == i + 2);
    }
    xl_router_close(&router, now);
    CHECK(router.state == XL_ROUTER_CLOSING);
    xl_router_close(&router, now);
    CHECK(run_until(XL_ROUTER_OFF, 2000));
    CHECK(fake.port == 0 && fake.deletes == 1 && fake.strange == 0);
    xl_router_close(&router, now);
    CHECK(router.state == XL_ROUTER_OFF);
    end();
}

static void follows_a_new_address(void) {
    begin();
    ask();
    CHECK(run_until(XL_ROUTER_OPEN, 3000));
    fake.outside = "198.51.100.9";
    now += 1800000;
    run_until(XL_ROUTER_ASKING, 1500);
    CHECK(router.state == XL_ROUTER_OPEN && is_outside(198, 51, 100, 9, game_port));
    /* Without an answer it is open until the hour is over. */
    fake.is_silent = 1;
    now += 1800000;
    run_until(XL_ROUTER_FAILED, 8000);
    CHECK(router.state == XL_ROUTER_OPEN);
    for (int i = 0; i < 4; i++) {
        now += 300000;
        run_until(XL_ROUTER_FAILED, 8000);
    }
    CHECK(router.state == XL_ROUTER_FAILED && router.problem == XL_ROUTER_NO_ANSWER);
    end();
}

static void takes_every_way_of_answering(void) {
    for (int i = 0; i < 16; i++) {
        begin();
        fake.is_chunked = i & 1;
        fake.has_no_length = (i & 2) != 0;
        fake.pieces = (i & 4) != 0 ? 61 : 0;
        fake.stays_open = (i & 8) != 0;
        ask();
        CHECK(run_until(XL_ROUTER_OPEN, 16000));
        CHECK(is_outside(203, 0, 113, 7, game_port) && fake.port == game_port && fake.strange == 0);
        end();
    }
}

static void finds_a_free_port(void) {
    begin();
    fake.taken = 2;
    ask();
    CHECK(run_until(XL_ROUTER_OPEN, 3000));
    CHECK(is_outside(203, 0, 113, 7, game_port + 2) && fake.port == game_port + 2 && fake.inside == game_port);
    xl_router_close(&router, now);
    CHECK(run_until(XL_ROUTER_OFF, 2000) && fake.port == 0);
    end();
    begin();
    fake.taken = 99;
    ask();
    CHECK(run_until(XL_ROUTER_FAILED, 9000));
    CHECK(router.problem == XL_ROUTER_REFUSED && fake.adds == 15);
    end();
}

static void takes_one_that_only_opens_for_good(void) {
    begin();
    fake.only_lasting = 1;
    ask();
    CHECK(run_until(XL_ROUTER_OPEN, 3000) && fake.lease == 0 && fake.port == game_port);
    xl_router_close(&router, now);
    CHECK(run_until(XL_ROUTER_OFF, 2000) && fake.port == 0);
    end();
}

static void tells_why_not(void) {
    static const char *const shared[] = {"192.168.1.4", "100.72.3.4", "10.0.0.2", "172.20.1.1", "169.254.3.3"};
    static const char *const none[] = {"", "0.0.0.0", "what", "1.2.3", "1.2.3.400"};
    begin();
    fake.refuses = 1;
    ask();
    CHECK(run_until(XL_ROUTER_FAILED, 9000) && router.problem == XL_ROUTER_REFUSED);
    xl_router_close(&router, now);
    CHECK(router.state == XL_ROUTER_OFF && fake.deletes == 0);
    end();
    begin();
    fake.is_silent = 1;
    ask();
    CHECK(run_until(XL_ROUTER_FAILED, 9000) && router.problem == XL_ROUTER_NO_ANSWER);
    CHECK(fake.searches == 12);
    end();
    for (int i = 0; i < 5; i++) {
        begin();
        fake.outside = shared[i];
        ask();
        CHECK(run_until(XL_ROUTER_FAILED, 9000) && router.problem == XL_ROUTER_SHARED && fake.adds == 0);
        end();
        begin();
        fake.outside = none[i];
        ask();
        CHECK(run_until(XL_ROUTER_FAILED, 9000) && router.problem == XL_ROUTER_NO_ANSWER && fake.adds == 0);
        end();
    }
    memset(&router, 0, sizeof router);
    const xl_router_places nowhere = {
        {{0, 0, 0, 0}, 0}, {{127, 0, 0, 2}, upnp_port}, {{{127, 0, 0, 9}, pmp_port}, {{127, 0, 0, 3}, pmp_port}}};
    xl_router_open_at(&router, game_port, &nowhere, now);
    CHECK(router.state == XL_ROUTER_FAILED && router.problem == XL_ROUTER_NO_NETWORK);
}

static void needs_no_router(void) {
    const xl_router_places direct = {
        {{203, 0, 113, 50}, 0}, {{127, 0, 0, 2}, upnp_port}, {{{127, 0, 0, 9}, pmp_port}, {{127, 0, 0, 3}, pmp_port}}};
    xl_router_open_at(&router, game_port, &direct, now);
    CHECK(router.state == XL_ROUTER_OPEN && is_outside(203, 0, 113, 50, game_port));
    xl_router_close(&router, now);
    CHECK(router.state == XL_ROUTER_OFF);
}

static void uses_the_other_way(void) {
    const uint8_t outside[4] = {203, 0, 113, 8};
    begin();
    fake.is_silent = 1;
    fake.has_pmp = 1;
    memcpy(fake.pmp_outside, outside, 4);
    ask();
    CHECK(run_until(XL_ROUTER_OPEN, 9000));
    CHECK(is_outside(203, 0, 113, 8, game_port) && fake.port == game_port && fake.lease == 3600 &&
          fake.inside == game_port);
    now += 1800000;
    fake.port = 0;
    run_until(XL_ROUTER_ASKING, 6000);
    CHECK(router.state == XL_ROUTER_OPEN && fake.port == game_port);
    xl_router_close(&router, now);
    CHECK(run_until(XL_ROUTER_OFF, 2000) && fake.port == 0 && fake.strange == 0);
    end();
    begin(); /* UPnP is there, and says no */
    fake.refuses = 1;
    fake.has_pmp = 1;
    memcpy(fake.pmp_outside, outside, 4);
    ask();
    CHECK(run_until(XL_ROUTER_OPEN, 9000) && is_outside(203, 0, 113, 8, game_port));
    end();
    begin();
    fake.is_silent = fake.has_pmp = 1;
    fake.pmp_result = 2;
    ask();
    CHECK(run_until(XL_ROUTER_FAILED, 9000) && router.problem == XL_ROUTER_REFUSED);
    end();
    begin();
    fake.is_silent = fake.has_pmp = 1;
    fake.pmp_outside[0] = 10;
    ask();
    CHECK(run_until(XL_ROUTER_FAILED, 9000) && router.problem == XL_ROUTER_SHARED);
    end();
    begin(); /* a port that no code can name */
    fake.is_silent = fake.has_pmp = 1;
    fake.pmp_gives = 5000;
    memcpy(fake.pmp_outside, outside, 4);
    ask();
    CHECK(run_until(XL_ROUTER_FAILED, 9000) && router.problem == XL_ROUTER_REFUSED);
    step_pmp();
    CHECK(fake.port == 0);
    end();
}

static void leaves_nothing_behind(void) {
    begin(); /* stopped while the router is being told */
    fake.is_deaf = 1;
    ask();
    while (fake.port == 0 && run_until(XL_ROUTER_ASKING, 10)) {
    }
    CHECK(fake.port == game_port);
    fake.is_deaf = 0;
    xl_router_close(&router, now);
    CHECK(router.state == XL_ROUTER_CLOSING);
    close(fake.line);
    fake.line = -1;
    CHECK(run_until(XL_ROUTER_OFF, 2000) && fake.port == 0);
    end();
    begin(); /* a router that went away does not hold anybody up */
    ask();
    CHECK(run_until(XL_ROUTER_OPEN, 3000));
    fake.is_deaf = 1;
    fake.stays_open = 1;
    close(fake.http);
    xl_router_close(&router, now);
    CHECK(run_until(XL_ROUTER_OFF, 2000));
    fake.http = open_fake(SOCK_STREAM, "127.0.0.2", http_port);
    end();
}

static void goes_on_with_another_service(void) {
    begin();
    fake.services = "<URLBase>http://127.0.0.2:38781</URLBase><serviceList>"
                    "<service><serviceType>urn:schemas-upnp-org:service:WANPPPConnection:1</"
                    "serviceType><controlURL>http://10.9.9.9/x</controlURL></service>"
                    "<service><serviceType>urn:schemas-upnp-org:service:WANPPPConnection:1</"
                    "serviceType><controlURL>http://127.0.0.2:9/x</controlURL></service>"
                    "<service><serviceType>urn:schemas-upnp-org:service:WANIPConnection:2</"
                    "serviceType><controlURL>ctl</controlURL></service>"
                    "</serviceList>";
    ask();
    CHECK(run_until(XL_ROUTER_OPEN, 9000) && fake.port == game_port && fake.strange == 0);
    end();
}

/* Whatever comes in, it only ends without an open port, and only the sender itself is asked anything. */
static void stands_strange_answers(void) {
    static char large[69000];
    static const char *const places[] = {"http://10.1.2.3:80/x",
                                         "http://127.0.0.3:38781/root.xml",
                                         "https://127.0.0.2/x",
                                         "http://router.lan/x",
                                         "http://127.0.0.2:0/x",
                                         "http://127.0.0.2:99999/x",
                                         "http://127.0.0.2:38781/a\"b",
                                         "",
                                         "http://",
                                         "http://127.0.0.2"};
    static const char *const texts[] = {
        "",
        "<service>",
        "<service></service>",
        "<service><serviceType></serviceType></service>",
        "<service><serviceType>urn:schemas-upnp-org:service:WANIPConnection:1</serviceType></service>",
        "<service><serviceType>urn:schemas-upnp-org:service:WANIPConnection:1</serviceType><controlURL>/a "
        "b</controlURL></service>",
        "<service><serviceType>urn:schemas-upnp-org:service:WANIPConnection:1\"</serviceType><controlURL>/a</"
        "controlURL></service>",
        "<service><serviceType>urn:schemas-upnp-org:service:WANIPConnection:1</serviceType><controlURL>/a",
        "<service><serviceType>urn:schemas-upnp-org:service:WANIPConnection:1</serviceType><controlURL>http://8.8.8.8/"
        "a</controlURL></service>"};
    for (size_t i = 0; i < sizeof places / sizeof places[0]; i++) {
        begin();
        fake.location = places[i];
        ask();
        CHECK(run_until(XL_ROUTER_FAILED, 12000) && fake.adds == 0);
        end();
    }
    for (size_t i = 0; i < sizeof texts / sizeof texts[0]; i++) {
        begin();
        fake.answer = texts[i];
        ask();
        CHECK(run_until(XL_ROUTER_FAILED, 12000) && fake.adds == 0);
        end();
    }
    memset(large, 'x', sizeof large - 1);
    for (int i = 0; i < 2; i++) { /* more than there is room for */
        begin();
        fake.answer = large;
        fake.is_chunked = i;
        ask();
        CHECK(run_until(XL_ROUTER_FAILED, 12000) && fake.adds == 0);
        end();
    }
    for (size_t i = 0; i + 10 < sizeof large; i += 9) {
        memcpy(large + i, "<service>", 9);
    }
    begin();
    fake.answer = large;
    ask();
    CHECK(run_until(XL_ROUTER_FAILED, 12000));
    end();
}

/* Random damage to what the router says. The sanitizers watch. */
static void stands_damage(void) {
    uint32_t dice = 99;
    for (int round = 0; round < 150; round++) {
        begin();
        fake.is_chunked = round & 1;
        ask();
        for (int i = 0; i < 1600 && router.state == XL_ROUTER_ASKING; i++) {
            const int before = fake.out_size;
            step_search();
            step_http();
            if (fake.out_size > 0 && (before == 0 || fake.out_sent < fake.out_size)) {
                for (int k = 0; k < 4; k++) {
                    dice = (dice * 1103515245U) + 12345U;
                    fake.out[(dice >> 8) % (uint32_t)fake.out_size] = (char)(dice >> 24);
                }
            }
            /* straight into it as well, after it has come */
            if (router.answer_size > 20) {
                dice = (dice * 1103515245U) + 12345U;
                router.answer[(dice >> 8) % (uint32_t)router.answer_size] = (char)(dice >> 24);
            }
            xl_router_update(&router, now);
            now += 10;
        }
        CHECK(router.state != XL_ROUTER_ASKING);
        end();
    }
}

static void knows_public_addresses(void) {
    static const char *const in[] = {"10.0.0.1",        "172.16.0.1",  "172.31.255.1", "192.168.4.4", "127.0.0.1",
                                     "100.64.0.1",      "100.127.1.1", "169.254.1.1",  "0.1.2.3",     "224.0.0.1",
                                     "255.255.255.255", "192.0.0.8",   "198.18.0.1"};
    static const char *const out[] = {"8.8.8.8",    "172.15.0.1",  "172.32.0.1", "192.169.0.1",
                                      "100.63.1.1", "100.128.0.1", "198.20.0.1", "223.1.1.1"};
    xl_address address;
    for (size_t i = 0; i < sizeof in / sizeof in[0]; i++) {
        CHECK(xl_read_address(in[i], &address) && !xl_is_public(&address));
    }
    for (size_t i = 0; i < sizeof out / sizeof out[0]; i++) {
        CHECK(xl_read_address(out[i], &address) && xl_is_public(&address));
    }
}

void test_router(void) {
    memset(&router, 0, sizeof router);
    now = 1000;
    knows_public_addresses();
    needs_no_router();
    opens_and_closes();
    follows_a_new_address();
    takes_every_way_of_answering();
    finds_a_free_port();
    takes_one_that_only_opens_for_good();
    tells_why_not();
    uses_the_other_way();
    leaves_nothing_behind();
    goes_on_with_another_service();
    stands_strange_answers();
    stands_damage();
}
