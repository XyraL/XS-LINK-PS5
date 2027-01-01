#include "xl_router.h"

#include <string.h>

/*
 * UPnP: the router answers a search with the address of its description, which names the services that it has. The one
 * for the way to the internet is then told what to do over HTTP. NAT-PMP is two small packets, and is tried after it.
 * What comes in may be broken or meant to do harm, so each text has a fixed room and addresses have to be in this
 * network.
 */

enum {
    router_idle,
    router_search,
    router_describe,
    router_ask_address,
    router_add,
    router_pmp_address,
    router_pmp_add,
    router_delete,
};

enum {
    router_most_ports = 15, /* that are tried when somebody else at home has the first one */
    router_lease = 3600,    /* seconds, so that it goes away when the console is switched off */
    router_renew = router_lease / 2 * 1000,
    router_again = 300000, /* when renewing did not work */
    router_most_misses = 5,
    router_search_time = 3500,
    router_pmp_time = 2500,
    router_answer_time = 4000,
    router_close_time = 1500,
};

/* --- Addresses --- */

int xl_is_public(const xl_address *address) {
    const uint8_t *const ip = address->ip;
    const int is_private = ip[0] == 10 || (ip[0] == 172 && ip[1] >= 16 && ip[1] < 32) || (ip[0] == 192 && ip[1] == 168);
    const int is_shared = ip[0] == 100 && ip[1] >= 64 && ip[1] < 128; /* by all customers of a provider */
    const int is_special = ip[0] == 0 || ip[0] == 127 || ip[0] >= 224 || (ip[0] == 169 && ip[1] == 254) ||
                           (ip[0] == 192 && ip[1] == 0 && ip[2] == 0) || (ip[0] == 198 && (ip[1] == 18 || ip[1] == 19));
    return !is_private && !is_shared && !is_special;
}

static int router_has_ip(const xl_address *address, const uint8_t ip[4]) {
    return memcmp(address->ip, ip, 4) == 0;
}

/* Whether it can be a device in the same network. */
static int router_is_near(const xl_router *router, const xl_address *address) {
    return address->ip[0] == 127 ? router->places.own.ip[0] == 127 : !xl_is_public(address) && address->ip[0] < 224;
}

/* --- Texts --- */

static char router_small(char letter) {
    return (char)(letter >= 'A' && letter <= 'Z' ? letter - 'A' + 'a' : letter);
}

/* The value of a line such as "Location: ...", or 0. `name` has small letters. */
static const char *router_header(const char *text, const char *name) {
    for (const char *line = text; line && line[0] != '\r' && line[0] != '\0';) {
        size_t i = 0;
        while (name[i] != '\0' && router_small(line[i]) == name[i]) {
            i++;
        }
        if (name[i] == '\0' && line[i] == ':') {
            line += i + 1;
            while (*line == ' ' || *line == '\t') {
                line++;
            }
            return line;
        }
        line = strstr(line, "\r\n");
        line = line ? line + 2 : 0;
    }
    return 0;
}

/* Only plain letters, and none that would end the text in a request. Returns 0 when it does not fit. */
static int router_copy(char *out, size_t room, const char *from, const char *end) {
    size_t size = 0;
    while (from < end && *from != '\0') {
        const char letter = *from;
        if (letter <= ' ' || letter > '~' || letter == '"' || letter == '<' || letter == '>' || size + 1 >= room) {
            out[0] = '\0';
            return 0;
        }
        out[size++] = letter;
        from += end - from >= 5 && memcmp(from, "&amp;", 5) == 0 ? 5 : 1;
    }
    out[size] = '\0';
    return 1;
}

/* What is in <name ...>...</name>, without the spaces around it. Returns 0 when it is not there. */
static int router_tag(const char *from, const char *end, const char *name, char *out, size_t room) {
    const size_t size = strlen(name);
    out[0] = '\0';
    for (const char *at = strstr(from, name); at && at < end; at = strstr(at + 1, name)) {
        if (at == from || at[-1] != '<' || (at[size] != '>' && at[size] != ' ')) {
            continue;
        }
        const char *text = strstr(at, ">");
        const char *stop = text ? strstr(text, "<") : 0;
        if (!stop || stop > end) {
            return 0;
        }
        text++;
        while (text < stop && (*text == ' ' || *text == '\t' || *text == '\r' || *text == '\n')) {
            text++;
        }
        while (stop > text && (stop[-1] == ' ' || stop[-1] == '\t' || stop[-1] == '\r' || stop[-1] == '\n')) {
            stop--;
        }
        return router_copy(out, room, text, stop) && out[0] != '\0';
    }
    return 0;
}

/* Reads "http://192.168.0.1:5000/path". Names instead of numbers are not for a router at home. */
static int router_url(const char *text, xl_address *address, char *path, size_t room) {
    char place[22];
    if (strncmp(text, "http://", 7) != 0) {
        return 0;
    }
    text += 7;
    const char *const slash = strstr(text, "/");
    const char *const end = slash ? slash : text + strlen(text);
    if (!router_copy(place, sizeof place, text, end) || !xl_read_address(place, address)) {
        return 0;
    }
    if (!strstr(place, ":")) {
        address->port = 80;
    }
    const char *const rest = slash ? slash : "/";
    return router_copy(path, room, rest, rest + strlen(rest));
}

/* --- HTTP --- */

static void router_put(xl_router *router, const char *text) {
    const int size = (int)strlen(text);
    if (router->request_size + size <= (int)sizeof router->request) {
        memcpy(router->request + router->request_size, text, (size_t)size);
        router->request_size += size;
    } else {
        router->request_size = (int)sizeof router->request + 1; /* never sent */
    }
}

static void router_write_number(uint32_t number, char out[12]) {
    char digits[12];
    int count = 0;
    do {
        digits[count++] = (char)('0' + (number % 10));
        number /= 10;
    } while (number > 0);
    for (int i = 0; i < count; i++) {
        out[i] = digits[count - 1 - i];
    }
    out[count] = '\0';
}

static void router_write_ip(const xl_address *address, char out[22]) {
    size_t size = 0;
    for (int i = 0; i < 4; i++) {
        if (i > 0) {
            out[size++] = '.';
        }
        router_write_number(address->ip[i], out + size);
        size += strlen(out + size);
    }
}

static void router_send(xl_router *router, const xl_address *to, uint64_t now) {
    router->request_sent = 0;
    router->answer_size = 0;
    router->answer[0] = '\0';
    router->asked_at = now;
    xl_line_close(&router->line);
    if (router->request_size <= (int)sizeof router->request) {
        xl_line_open(&router->line, to);
    }
}

static void router_start_request(xl_router *router, const char *method, const xl_address *to, const char *path) {
    char place[22];
    char number[12];
    router->request_size = 0;
    router_write_ip(to, place);
    router_write_number(to->port, number);
    router_put(router, method);
    router_put(router, " ");
    router_put(router, path);
    router_put(router, " HTTP/1.1\r\nHost: ");
    router_put(router, place);
    router_put(router, ":");
    router_put(router, number);
    router_put(router, "\r\nConnection: close\r\n");
}

static int router_is_chunked(const char *answer) {
    const char *const value = router_header(answer, "transfer-encoding");
    return value && router_small(value[0]) == 'c';
}

/* Where its text begins, or 0 when that has not come yet. */
static char *router_body(xl_router *router) {
    char *const end = (char *)strstr(router->answer, "\r\n\r\n");
    return end ? end + 4 : 0;
}

static int router_is_complete(xl_router *router) {
    const char *const body = router_body(router);
    if (!body) {
        return 0;
    }
    const int size = router->answer_size - (int)(body - router->answer);
    if (router_is_chunked(router->answer)) {
        return size >= 5 && memcmp(router->answer + router->answer_size - 5, "0\r\n\r\n", 5) == 0;
    }
    const char *value = router_header(router->answer, "content-length");
    int length = 0;
    for (; value && *value >= '0' && *value <= '9' && length < XL_ROUTER_TEXT; value++) {
        length = (length * 10) + (*value - '0');
    }
    return value && size >= length;
}

/* Takes the sizes between the pieces out. */
static void router_join_chunks(char *body) {
    char *out = body;
    const char *in = body;
    const char *const end = body + strlen(body);
    for (;;) {
        size_t size = 0;
        int digits = 0;
        for (; digits < 5; in++, digits++) {
            const char letter = router_small(*in);
            const int digit = letter >= '0' && letter <= '9'   ? letter - '0'
                              : letter >= 'a' && letter <= 'f' ? letter - 'a' + 10
                                                               : -1;
            if (digit < 0) {
                break;
            }
            size = (size * 16) + (size_t)digit;
        }
        in = strstr(in, "\r\n");
        if (digits == 0 || size == 0 || !in || size > (size_t)(end - in) - 2) {
            break;
        }
        memmove(out, in + 2, size);
        out += size;
        in += 2 + size;
        in += in[0] == '\r' && in[1] == '\n' ? 2 : 0;
    }
    *out = '\0';
}

/* Returns 1 with the whole answer, 0 while it is on its way, and -1 when there will be none. */
static int router_talk(xl_router *router, uint64_t now) {
    int is_over = now - router->asked_at > router_answer_time;
    if (!router->line.is_open) {
        return -1;
    }
    while (router->request_sent < router->request_size) {
        const long sent = xl_line_send(&router->line, router->request + router->request_sent,
                                       (size_t)(router->request_size - router->request_sent));
        if (sent <= 0) {
            return sent < 0 || is_over ? -1 : 0;
        }
        router->request_sent += (int)sent;
    }
    while (!is_over && router->answer_size < XL_ROUTER_TEXT) {
        const long got = xl_line_receive(&router->line, router->answer + router->answer_size,
                                         (size_t)(XL_ROUTER_TEXT - router->answer_size));
        if (got == 0) {
            break;
        }
        is_over = got < 0;
        router->answer_size += got > 0 ? (int)got : 0;
        router->answer[router->answer_size] = '\0';
    }
    if (!is_over && router->answer_size < XL_ROUTER_TEXT && !router_is_complete(router)) {
        return 0;
    }
    xl_line_close(&router->line);
    char *const body = router_body(router);
    if (!body || strncmp(router->answer, "HTTP/1.", 7) != 0) {
        return -1;
    }
    if (router_is_chunked(router->answer)) {
        router_join_chunks(body);
    }
    return 1;
}

static int router_said_yes(const xl_router *router) {
    return strncmp(router->answer + 8, " 200", 4) == 0;
}

/* --- What the router is told --- */

static void router_argument(char *out, size_t room, const char *name, const char *value) {
    const char *const parts[] = {"<", name, ">", value, "</", name, ">"};
    size_t size = strlen(out);
    for (int i = 0; i < 7; i++) {
        for (const char *from = parts[i]; *from != '\0' && size + 1 < room; from++) {
            out[size++] = *from;
        }
    }
    out[size] = '\0';
}

static void router_act(xl_router *router, const char *action, const char *arguments, uint64_t now) {
    char number[12];
    const char *const type = router->services[router->service].type;
    const char *const before =
        "<?xml version=\"1.0\"?>\r\n<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
        "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body><u:";
    const char *const parts[] = {
        before, action, " xmlns:u=\"", type, "\">", arguments, "</u:", action, "></s:Body></s:Envelope>\r\n"};
    size_t size = 0;
    for (int i = 0; i < 9; i++) {
        size += strlen(parts[i]);
    }
    router_start_request(router, "POST", &router->services[router->service].address,
                         router->services[router->service].path);
    router_put(router, "Content-Type: text/xml; charset=\"utf-8\"\r\nSOAPAction: \"");
    router_put(router, type);
    router_put(router, "#");
    router_put(router, action);
    router_put(router, "\"\r\nContent-Length: ");
    router_write_number((uint32_t)size, number);
    router_put(router, number);
    router_put(router, "\r\n\r\n");
    for (int i = 0; i < 9; i++) {
        router_put(router, parts[i]);
    }
    router_send(router, &router->services[router->service].address, now);
}

static void router_act_add(xl_router *router, uint64_t now) {
    char arguments[640] = "";
    char own[22];
    char outside[12];
    char inside[12];
    char lease[12];
    router_write_ip(&router->places.own, own);
    router_write_number(router->seen.port, outside);
    router_write_number(router->port, inside);
    router_write_number(router->is_lasting ? 0 : router_lease, lease);
    router_argument(arguments, sizeof arguments, "NewRemoteHost", "");
    router_argument(arguments, sizeof arguments, "NewExternalPort", outside);
    router_argument(arguments, sizeof arguments, "NewProtocol", "UDP");
    router_argument(arguments, sizeof arguments, "NewInternalPort", inside);
    router_argument(arguments, sizeof arguments, "NewInternalClient", own);
    router_argument(arguments, sizeof arguments, "NewEnabled", "1");
    router_argument(arguments, sizeof arguments, "NewPortMappingDescription", "LINK");
    router_argument(arguments, sizeof arguments, "NewLeaseDuration", lease);
    router->step = router_add;
    router->services[XL_ROUTER_SERVICES] = router->services[router->service];
    router->is_opened = 1; /* even when its answer never comes */
    router->is_pmp = 0;
    router_act(router, "AddPortMapping", arguments, now);
}

static void router_act_delete(xl_router *router, uint64_t now) {
    char arguments[256] = "";
    char outside[12];
    router_write_number(router->outside.port, outside);
    router_argument(arguments, sizeof arguments, "NewRemoteHost", "");
    router_argument(arguments, sizeof arguments, "NewExternalPort", outside);
    router_argument(arguments, sizeof arguments, "NewProtocol", "UDP");
    router_act(router, "DeletePortMapping", arguments, now);
}

/* --- NAT-PMP --- */

static void router_pmp_send(xl_router *router, uint32_t lease) {
    uint8_t packet[12] = {0, 1};
    const uint16_t outside = lease != 0 ? router->seen.port : (uint16_t)0;
    packet[4] = (uint8_t)(router->port >> 8);
    packet[5] = (uint8_t)router->port;
    packet[6] = (uint8_t)(outside >> 8);
    packet[7] = (uint8_t)outside;
    packet[10] = (uint8_t)(lease >> 8);
    packet[11] = (uint8_t)lease;
    xl_socket_send(&router->socket, &router->places.gateways[router->gateway], packet, sizeof packet);
}

/* Each time after twice as long. */
static int router_is_time(xl_router *router, uint64_t now) {
    if (router->tries > 0 && now - router->asked_at < (uint64_t)125 << router->tries) {
        return 0;
    }
    router->asked_at = now;
    router->tries++;
    return 1;
}

/* Returns the size of the next answer from a gateway, whose place is in `gateway`. */
static size_t router_pmp_receive(xl_router *router, uint8_t packet[64], int *gateway) {
    xl_address from;
    for (int i = 0; i < 20; i++) {
        const size_t size = xl_socket_receive(&router->socket, &from, packet, 64);
        if (size == 0) {
            return 0;
        }
        for (*gateway = 0; *gateway < 2; (*gateway)++) {
            const xl_address *const known = &router->places.gateways[*gateway];
            if (router_has_ip(known, from.ip) && known->port == from.port && size >= 12 && packet[0] == 0) {
                return size;
            }
        }
    }
    return 0;
}

/* --- One step after the other --- */

static void router_note(xl_router *router, xl_router_problem problem) {
    router->problem = problem > router->problem ? problem : router->problem;
}

static void router_fail(xl_router *router, uint64_t now) {
    xl_line_close(&router->line);
    xl_socket_close(&router->socket);
    router->step = router_idle;
    if (router->state == XL_ROUTER_OPEN && ++router->misses < router_most_misses) {
        router->problem = XL_ROUTER_FINE; /* it is open for a while yet */
        router->again_at = now + router_again;
    } else {
        router->state = XL_ROUTER_FAILED;
    }
}

static void router_succeed(xl_router *router, uint64_t now) {
    xl_line_close(&router->line);
    xl_socket_close(&router->socket);
    router->state = XL_ROUTER_OPEN;
    router->problem = XL_ROUTER_FINE;
    router->outside = router->seen;
    router->step = router_idle;
    router->misses = 0;
    router->again_at = now + router_renew;
}

static void router_start(xl_router *router, uint64_t now) {
    xl_line_close(&router->line);
    xl_socket_close(&router->socket);
    router->problem = XL_ROUTER_NO_ANSWER;
    router->found_count = 0;
    router->found_next = 0;
    router->service_count = 0;
    router->service = 0;
    router->tries = 0;
    router->started_at = now;
    router->step = router_search;
    if (router->places.own.ip[0] == 0) {
        router->problem = XL_ROUTER_NO_NETWORK;
        router_fail(router, now);
    } else if (xl_is_public(&router->places.own)) { /* no router in between, as with a server on the internet */
        router->seen = router->places.own;
        router->seen.port = router->port;
        router_succeed(router, now);
    } else if (!xl_socket_open_from(&router->socket, &router->places.own)) {
        router->problem = XL_ROUTER_NO_NETWORK;
        router_fail(router, now);
    }
}

void xl_router_open_at(xl_router *router, uint16_t port, const xl_router_places *places, uint64_t now) {
    xl_router_stop(router);
    router->places = *places;
    router->port = port;
    router->seen.port = port;
    router->is_lasting = 0;
    router->misses = 0;
    router->state = XL_ROUTER_ASKING;
    router_start(router, now);
}

void xl_router_open(xl_router *router, uint16_t port, uint64_t now) {
    xl_router_places places = {
        {{0, 0, 0, 0}, 0}, {{239, 255, 255, 250}, 1900}, {{{0, 0, 0, 0}, 5351}, {{0, 0, 0, 0}, 5351}}};
    if (!xl_own_address(&places.own)) {
        places.own.ip[0] = 0;
    }
    for (int i = 0; i < 2; i++) { /* nearly all of them have the first or the last address in the network */
        memcpy(places.gateways[i].ip, places.own.ip, 3);
        places.gateways[i].ip[3] = (uint8_t)(i == 0 ? 1 : 254);
    }
    xl_router_open_at(router, port, &places, now);
}

void xl_router_stop(xl_router *router) {
    xl_line_close(&router->line);
    xl_socket_close(&router->socket);
    router->state = XL_ROUTER_OFF;
    router->step = router_idle;
    router->is_opened = 0;
}

void xl_router_close(xl_router *router, uint64_t now) {
    const int is_open = router->is_opened && (router->state == XL_ROUTER_OPEN || router->state == XL_ROUTER_ASKING);
    if (router->state == XL_ROUTER_CLOSING) {
        return;
    }
    xl_line_close(&router->line);
    xl_socket_close(&router->socket);
    if (!is_open) {
        xl_router_stop(router);
        return;
    }
    if (router->state == XL_ROUTER_ASKING) {
        router->outside.port = router->seen.port;
    }
    router->state = XL_ROUTER_CLOSING;
    router->step = router_delete;
    router->started_at = now;
    router->tries = 0;
    if (!router->is_pmp) {
        router->service = XL_ROUTER_SERVICES; /* the one that opened it */
        router_act_delete(router, now);
    } else if (!xl_socket_open_from(&router->socket, &router->places.own)) {
        xl_router_stop(router);
    }
}

static void router_take_device(xl_router *router, const xl_address *from, const char *text) {
    const char *const place = router_header(text, "location");
    xl_address address;
    char url[280];
    char path[256];
    const char *end = place;
    while (end && *end > ' ') {
        end++;
    }
    if (strncmp(text, "HTTP/1.1 200", 12) != 0 || !end || router->found_count >= XL_ROUTER_FOUND ||
        (!strstr(text, "InternetGatewayDevice") && !strstr(text, "WANIPConnection") &&
         !strstr(text, "WANPPPConnection"))) {
        return;
    }
    if (!router_copy(url, sizeof url, place, end) || !router_url(url, &address, path, sizeof path) ||
        !router_has_ip(&address, from->ip) || !router_is_near(router, from)) {
        return;
    }
    for (int i = 0; i < router->found_count; i++) {
        if (router_has_ip(&router->found[i].address, address.ip) && router->found[i].address.port == address.port &&
            strcmp(router->found[i].path, path) == 0) {
            return;
        }
    }
    router->found[router->found_count].address = address;
    memcpy(router->found[router->found_count].path, path, sizeof path);
    router->found_count++;
}

static void router_search_step(xl_router *router, uint64_t now) {
    static const char *const kinds[] = {"device:InternetGatewayDevice:1", "device:InternetGatewayDevice:2",
                                        "service:WANIPConnection:1"};
    char packet[1500];
    xl_address from;
    for (int i = 0; i < 50; i++) {
        const size_t size = xl_socket_receive(&router->socket, &from, (uint8_t *)packet, sizeof packet - 1);
        if (size == 0) {
            break;
        }
        packet[size < sizeof packet ? size : sizeof packet - 1] = '\0';
        router_take_device(router, &from, packet);
    }
    if (router->found_next < router->found_count) {
        router_start_request(router, "GET", &router->found[router->found_next].address,
                             router->found[router->found_next].path);
        router_put(router, "\r\n");
        router->step = router_describe;
        router_send(router, &router->found[router->found_next].address, now);
        router->found_next++;
    } else if (now - router->started_at > router_search_time) {
        router->step = router_pmp_address;
        router->started_at = now;
        router->tries = 0;
        if (router->problem == XL_ROUTER_SHARED) { /* it is the same router */
            router_fail(router, now);
        }
    } else if (router->tries < 4 && router_is_time(router, now)) {
        for (int i = 0; i < 3; i++) {
            const char *const parts[] = {
                "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 1\r\n"
                "ST: urn:schemas-upnp-org:",
                kinds[i], "\r\n\r\n"};
            size_t size = 0;
            for (int part = 0; part < 3; part++) {
                memcpy(packet + size, parts[part], strlen(parts[part]));
                size += strlen(parts[part]);
            }
            xl_socket_send(&router->socket, &router->places.search, (const uint8_t *)packet, size);
        }
    }
}

static void router_ask_service(xl_router *router, uint64_t now) {
    if (router->service < router->service_count) {
        router->step = router_ask_address;
        router_act(router, "GetExternalIPAddress", "", now);
    } else {
        router->step = router_search; /* the next device */
    }
}

static void router_next_service(xl_router *router, uint64_t now) {
    router->service++;
    router_ask_service(router, now);
}

static void router_describe_step(xl_router *router, uint64_t now) {
    const int result = router_talk(router, now);
    if (result == 0) {
        return;
    }
    const xl_address device = router->found[router->found_next - 1].address;
    const char *const body = result > 0 && router_said_yes(router) ? router_body(router) : "";
    xl_address base = device;
    char url[280];
    char path[256];
    /* Some give another port for everything else. */
    if (router_tag(body, body + strlen(body), "URLBase", url, sizeof url)) {
        xl_address given;
        if (router_url(url, &given, path, sizeof path) && router_has_ip(&given, device.ip)) {
            base = given;
        }
    }
    router->service_count = 0;
    router->service = 0;
    for (const char *at = strstr(body, "<service>"); at && router->service_count < XL_ROUTER_SERVICES;
         at = strstr(at + 1, "<service>")) {
        const char *const end = strstr(at, "</service>");
        char type[80];
        if (!end) {
            break;
        }
        if (!router_tag(at, end, "serviceType", type, sizeof type) ||
            (strncmp(type, "urn:schemas-upnp-org:service:WANIPConnection:", 45) != 0 &&
             strncmp(type, "urn:schemas-upnp-org:service:WANPPPConnection:", 46) != 0) ||
            !router_tag(at, end, "controlURL", url, sizeof url)) {
            continue;
        }
        xl_address address = base;
        if (strncmp(url, "http://", 7) == 0) {
            if (!router_url(url, &address, path, sizeof path) || !router_has_ip(&address, device.ip)) {
                continue;
            }
        } else {
            const size_t size = strlen(url);
            const size_t slash = url[0] == '/' ? 0 : 1;
            if (size + slash >= sizeof path) {
                continue;
            }
            path[0] = '/';
            memcpy(path + slash, url, size + 1);
        }
        router->services[router->service_count].address = address;
        memcpy(router->services[router->service_count].type, type, sizeof type);
        memcpy(router->services[router->service_count].path, path, sizeof path);
        router->service_count++;
    }
    router_ask_service(router, now);
}

static void router_address_step(xl_router *router, uint64_t now) {
    const int result = router_talk(router, now);
    if (result == 0) {
        return;
    }
    xl_address seen;
    char text[22];
    const char *const body = result > 0 && router_said_yes(router) ? router_body(router) : "";
    if (!router_tag(body, body + strlen(body), "NewExternalIPAddress", text, sizeof text) ||
        !xl_read_address(text, &seen) || seen.ip[0] == 0) {
        router_next_service(router, now); /* this way to the internet is not in use */
        return;
    }
    if (!xl_is_public(&seen)) {
        router_note(router, XL_ROUTER_SHARED);
        router_next_service(router, now);
        return;
    }
    memcpy(router->seen.ip, seen.ip, 4);
    router_act_add(router, now);
}

static void router_add_step(xl_router *router, uint64_t now) {
    const int result = router_talk(router, now);
    if (result == 0) {
        return;
    }
    if (result > 0 && router_said_yes(router)) {
        router_succeed(router, now);
        return;
    }
    router->is_opened = (uint8_t)(result < 0 || router->state == XL_ROUTER_OPEN);
    char error[12];
    const char *const body = result > 0 ? router_body(router) : "";
    const int has_error = router_tag(body, body + strlen(body), "errorCode", error, sizeof error);
    const int is_taken = has_error && (strcmp(error, "718") == 0 || strcmp(error, "729") == 0);
    if (is_taken && router->seen.port < router->port + router_most_ports - 1) {
        router->seen.port++;
        router_act_add(router, now);
    } else if (has_error && !is_taken && !router->is_lasting) {
        router->is_lasting = 1;
        router_act_add(router, now);
    } else {
        router_note(router, XL_ROUTER_REFUSED);
        router_next_service(router, now);
    }
}

static void router_pmp_address_step(xl_router *router, uint64_t now) {
    static const uint8_t question[2] = {0, 0};
    uint8_t packet[64];
    int gateway = 0;
    if (router_pmp_receive(router, packet, &gateway) > 0 && packet[1] == 128) {
        router->gateway = (uint8_t)gateway;
        memcpy(router->seen.ip, packet + 8, 4);
        if (packet[2] != 0 || packet[3] != 0 || !xl_is_public(&router->seen)) {
            router_note(router, packet[2] != 0 || packet[3] != 0 ? XL_ROUTER_REFUSED : XL_ROUTER_SHARED);
            router_fail(router, now);
            return;
        }
        router->step = router_pmp_add;
        router->started_at = now;
        router->tries = 0;
    } else if (now - router->started_at > router_pmp_time) {
        router_fail(router, now);
    } else if (router_is_time(router, now)) {
        for (int i = 0; i < 2; i++) {
            if (router_is_near(router, &router->places.gateways[i])) {
                xl_socket_send(&router->socket, &router->places.gateways[i], question, sizeof question);
            }
        }
    }
}

static void router_pmp_add_step(xl_router *router, uint64_t now) {
    uint8_t packet[64];
    int gateway = 0;
    const size_t size = router_pmp_receive(router, packet, &gateway);
    if (size > 0 && packet[1] == 129 && gateway == router->gateway) {
        const int given = size >= 16 ? (packet[10] << 8) | packet[11] : 0;
        const int is_good =
            packet[2] == 0 && packet[3] == 0 && given >= router->port && given < router->port + router_most_ports;
        if (!is_good) {
            router_pmp_send(router, 0);
            router_note(router, XL_ROUTER_REFUSED);
            router_fail(router, now);
            return;
        }
        router->seen.port = (uint16_t)given;
        router_succeed(router, now);
    } else if (now - router->started_at > router_pmp_time) {
        router_note(router, XL_ROUTER_REFUSED);
        router_fail(router, now);
    } else if (router_is_time(router, now)) {
        router->is_opened = 1;
        router->is_pmp = 1;
        router_pmp_send(router, router_lease);
    }
}

static void router_delete_step(xl_router *router, uint64_t now) {
    uint8_t packet[64];
    int gateway = 0;
    int is_done = now - router->started_at > router_close_time;
    if (!router->is_pmp) {
        is_done = is_done || router_talk(router, now) != 0;
    } else if (router_pmp_receive(router, packet, &gateway) > 0 && packet[1] == 129) {
        is_done = 1;
    } else if (!is_done && router_is_time(router, now)) {
        router_pmp_send(router, 0);
    }
    if (is_done) {
        xl_router_stop(router);
    }
}

void xl_router_update(xl_router *router, uint64_t now) {
    if (router->state == XL_ROUTER_OFF || router->state == XL_ROUTER_FAILED) {
        return;
    }
    switch (router->step) {
    case router_search:
        router_search_step(router, now);
        break;
    case router_describe:
        router_describe_step(router, now);
        break;
    case router_ask_address:
        router_address_step(router, now);
        break;
    case router_add:
        router_add_step(router, now);
        break;
    case router_pmp_address:
        router_pmp_address_step(router, now);
        break;
    case router_pmp_add:
        router_pmp_add_step(router, now);
        break;
    case router_delete:
        router_delete_step(router, now);
        break;
    default:
        if (now >= router->again_at) {
            router->seen = router->outside; /* the same port again */
            router_start(router, now);
        }
        break;
    }
}
