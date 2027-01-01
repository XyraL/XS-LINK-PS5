/* What hosts and admins can set and do. */
#include "xl_game.h"

static void has_words(void) {
    char text[16];
    uint16_t value = 0;
    for (int rule = 0; rule < XL_RULES; rule++) {
        const xl_rule_info *const about = xl_rule_about(rule);
        CHECK(about->key[0] != '\0' && xl_rule_named(about->key) == rule);
        CHECK(about->normal >= about->least && about->normal <= about->most);
        for (int i = about->least; i <= about->most; i++) { /* each one can be written and read again */
            xl_write_rule(rule, (uint16_t)i, text);
            CHECK(strlen(text) < sizeof text && xl_read_rule(rule, text, &value) && value == i);
        }
        snprintf(text, sizeof text, "%d", about->most + 1);
        CHECK(!xl_read_rule(rule, text, &value) && !xl_read_rule(rule, "", &value) && !xl_read_rule(rule, "x", &value));
    }
    CHECK(xl_read_rule(XL_RULE_CLOCK, "21:30", &value) && value == (21 * 60) + 30);
    CHECK(!xl_read_rule(XL_RULE_CLOCK, "24:00", &value) && !xl_read_rule(XL_RULE_CLOCK, "12:60", &value));
    CHECK(!xl_read_rule(XL_RULE_CLOCK, "12:3x", &value) && !xl_read_rule(XL_RULE_DAMAGE, "12:30", &value));
    CHECK(xl_read_rule(XL_RULE_VOICE, "everybody", &value) && value == XL_EVERYBODY);
    CHECK(xl_read_rule(XL_RULE_VOICE, "off", &value) && value == 0);
    CHECK(xl_read_rule(XL_RULE_DEATH, "off", &value) && value == 1);
    CHECK(xl_read_rule(XL_RULE_WEATHER, "rain", &value) && xl_weather(value) == 0x54a69840U);
    CHECK(!xl_read_rule(XL_RULE_DAMAGE, "99999999999999999999", &value) && !xl_read_rule(XL_RULES, "1", &value));
    CHECK(xl_rule_named("nothing") == -1 && xl_rule_about(-1)->key[0] == '\0' && xl_rule_about(99)->key[0] == '\0');
    CHECK(xl_weather(0) == 0 && xl_weather(XL_WEATHERS) != 0 && xl_weather(XL_WEATHERS + 1) == 0);
}

static game *start(int count) {
    game *const g = new_game(count, "");
    for (int i = 0; i < count; i++) {
        join(g, i, "");
        run(g, 60);
    }
    g->every_step = all_walk;
    run(g, 200);
    CHECK(joined_count(g) == count);
    return g;
}

static void tells_everybody(void) {
    game *const g = start(3);
    const uint32_t before = g->people[1].client->rules_version;
    for (int rule = 0; rule < XL_RULES; rule++) {
        CHECK(g->people[1].client->rules[rule] == xl_rule_about(rule)->normal);
    }
    xl_server_set_rule(g->server, XL_RULE_JUMP, 7);
    xl_server_set_rule(g->server, XL_RULE_DAMAGE, 9999);
    xl_server_set_rule(g->server, XL_RULE_DAY, 0);
    xl_server_set_rule(g->server, XL_RULES, 1);
    xl_server_set_rule(g->server, -1, 1);
    run(g, 100);
    for (int i = 0; i < 3; i++) {
        CHECK(g->people[i].client->rules[XL_RULE_JUMP] == 7 && g->people[i].client->rules[XL_RULE_DAMAGE] == 300);
        CHECK(g->people[i].client->rules[XL_RULE_DAY] == 10 && g->people[i].client->rules_version > before);
    }
    /* Damage between players. */
    xl_client_hit(g->people[0].client, 1, 30, 1);
    run(g, 60);
    CHECK(g->people[1].hits == 1 && g->people[1].event.number == 90);
    xl_client_hit(g->people[0].client, 1, 100, 1);
    run(g, 60);
    CHECK(g->people[1].hits == 2 && g->people[1].event.number == 255);
    xl_server_set_rule(g->server, XL_RULE_DEATH, 1);
    xl_client_hit(g->people[0].client, 1, 100, 1);
    run(g, 60);
    CHECK(g->people[1].hits == 2);
    end_game(g);
}

static void has_its_own_time(void) {
    game *const g = start(3);
    const xl_world noon = {43200, 0x77};
    CHECK(g->server->leader == 0 && xl_client_set_world(g->people[0].client, &noon));
    run(g, 100);
    CHECK(g->people[1].client->world.time == 43200);
    xl_server_set_rule(g->server, XL_RULE_CLOCK, 20 * 60);
    xl_server_set_rule(g->server, XL_RULE_TIME, 2);
    xl_server_set_rule(g->server, XL_RULE_WEATHER, 10);
    run(g, 200);
    for (int i = 0; i < 3; i++) { /* also the one who had the time before */
        CHECK(g->people[i].client->leader == XL_NOBODY);
        CHECK(g->people[i].client->world.time == 72000 && g->people[i].client->world.weather == xl_weather(10));
    }
    CHECK(!xl_client_set_world(g->people[0].client, &noon));
    xl_server_set_rule(g->server, XL_RULE_DAY, 24); /* a minute in the game for each second */
    xl_server_set_rule(g->server, XL_RULE_TIME, 1);
    run(g, 30000);
    const uint32_t later = g->people[2].client->world.time;
    CHECK(later > 72000 + (18 * 60) && later < 72000 + (32 * 60));
    xl_server_set_rule(g->server, XL_RULE_CLOCK, 8 * 60);
    run(g, 100);
    CHECK(g->people[2].client->world.time >= 28800 && g->people[2].client->world.time < 28900);
    xl_server_set_rule(g->server, XL_RULE_TIME, 0);
    run(g, 100);
    CHECK(g->people[1].client->leader == 0);
    end_game(g);
}

static void command(game *g, int from, xl_command what, int player, uint32_t number, const char *text) {
    CHECK(xl_client_command(g->people[from].client, what, (uint8_t)player, number, text));
    run(g, 100);
}

static void has_admins(void) {
    game *const g = start(4);
    command(g, 1, XL_COMMAND_RULE, XL_RULE_JUMP, 5, ""); /* a guest can do nothing */
    command(g, 1, XL_COMMAND_KICK, 2, 0, "");
    command(g, 1, XL_COMMAND_LOGIN, 0, 0, "");
    CHECK(strcmp(g->people[1].last, "This game has no password for admins.") == 0);
    CHECK(g->server->rules[XL_RULE_JUMP] == 0 && joined_count(g) == 4);

    xl_server_set_admin_password(g->server, "boss");
    command(g, 1, XL_COMMAND_LOGIN, 0, 0, "wrong");
    CHECK(g->people[1].client->level == XL_GUEST);
    command(g, 1, XL_COMMAND_LOGIN, 0, 0, "boss");
    CHECK(g->people[1].client->level == XL_ADMIN && g->people[3].client->players[1].level == XL_ADMIN);
    xl_server_set_level(g->server, 0, XL_OWNER);
    run(g, 60);
    CHECK(g->people[0].client->level == XL_OWNER && g->people[1].client->players[0].level == XL_OWNER);

    command(g, 1, XL_COMMAND_RULE, XL_RULE_JUMP, 5, "");
    command(g, 1, XL_COMMAND_RULE, 200, 5, "");
    command(g, 1, XL_COMMAND_PVP, 0, 0, "");
    CHECK(g->people[3].client->rules[XL_RULE_JUMP] == 5 && !g->people[3].client->is_pvp);

    /* Orders go to those who are meant. */
    command(g, 1, XL_COMMAND_ANNOUNCE, 0, 0, "Race in five minutes");
    for (int i = 0; i < 4; i++) {
        CHECK(g->people[i].orders == 1 && strcmp(g->people[i].event.text, "Race in five minutes") == 0);
        CHECK(g->people[i].event.number == XL_ORDER_ANNOUNCE && g->people[i].event.player == 1);
    }
    command(g, 1, XL_COMMAND_BRING, 2, 0, "");
    CHECK(g->people[2].orders == 2 && g->people[3].orders == 1 && g->people[2].event.number == XL_ORDER_GO);
    CHECK(away(g->people[2].event.place, walker(1, g->net.now).position) < 2.0F);
    command(g, 1, XL_COMMAND_FREEZE, XL_NOBODY, 1, ""); /* not the owner, and not themselves */
    CHECK(g->people[0].orders == 1 && g->people[1].orders == 1 && g->people[2].orders == 3);
    CHECK(g->people[3].orders == 2 && g->people[3].event.number == XL_ORDER_FREEZE && g->people[3].event.other == 1);
    command(g, 1, XL_COMMAND_HEAL, XL_NOBODY, 0, "");
    CHECK(g->people[0].orders == 2 && g->people[1].orders == 2);
    command(g, 1, XL_COMMAND_HEAL, 20, 0, ""); /* nobody is there */
    CHECK(g->people[0].orders == 2);

    /* Nobody does anything to somebody of the same level or above. */
    command(g, 1, XL_COMMAND_KICK, 0, 0, "");
    command(g, 1, XL_COMMAND_KICK, 1, 0, "");
    command(g, 1, XL_COMMAND_ADMIN, 2, 1, "");
    CHECK(joined_count(g) == 4 && g->people[2].client->level == XL_GUEST);
    command(g, 0, XL_COMMAND_ADMIN, 2, 1, "");
    CHECK(g->people[2].client->level == XL_ADMIN);
    command(g, 1, XL_COMMAND_KICK, 2, 0, "");
    CHECK(joined_count(g) == 4);
    command(g, 0, XL_COMMAND_ADMIN, 2, 0, "");
    CHECK(g->people[2].client->level == XL_GUEST && g->people[1].client->players[2].level == XL_GUEST);

    /* Silence. */
    const int chats = g->people[0].chats;
    command(g, 1, XL_COMMAND_SILENCE, 2, 1, "");
    xl_client_chat(g->people[2].client, "Can you read me?");
    run(g, 100);
    CHECK(g->people[0].chats == chats && strcmp(g->people[2].last, "An admin has silenced you.") == 0);
    command(g, 1, XL_COMMAND_SILENCE, 2, 0, "");
    xl_client_chat(g->people[2].client, "And now?");
    run(g, 100);
    CHECK(g->people[0].chats == chats + 1 && strcmp(g->people[0].last, "And now?") == 0);

    /* Out, and not in again. */
    command(g, 1, XL_COMMAND_BAN, 2, 0, "");
    CHECK(g->people[2].client->status == XL_OFFLINE && g->people[2].client->reason == XL_KICKED);
    CHECK(g->server->ban_count == 1);
    join(g, 2, "");
    run(g, 1000);
    CHECK(g->people[2].client->status != XL_JOINED);
    command(g, 1, XL_COMMAND_FORGIVE, 0, 0, "");
    join(g, 2, "");
    run(g, 1000);
    CHECK(g->people[2].client->status == XL_JOINED && g->people[2].client->level == XL_GUEST);
    xl_server_command(g->server, XL_COMMAND_KICK, 0, 0, NULL); /* the host itself may do all */
    run(g, 100);
    CHECK(g->people[0].client->status == XL_OFFLINE);
    end_game(g);
}

static void stops_guessing(void) {
    game *const g = start(2);
    xl_server_set_admin_password(g->server, "boss");
    for (int i = 0; i < 30; i++) {
        xl_client_command(g->people[1].client, XL_COMMAND_LOGIN, 0, 0, "guess");
        run(g, 200);
    }
    command(g, 1, XL_COMMAND_LOGIN, 0, 0, "boss"); /* too late */
    CHECK(g->people[1].client->level == XL_GUEST);
    end_game(g);
}

static void remembers_bans(void) {
    game *const g = start(1);
    for (int i = 0; i < XL_BANS + 5; i++) {
        const uint8_t ip[4] = {9, 9, 9, (uint8_t)i};
        xl_server_ban_address(g->server, ip);
        xl_server_ban_address(g->server, ip);
    }
    const uint8_t practice[4] = {0, 77, 0, 1};
    xl_server_ban_address(g->server, practice);
    CHECK(g->server->ban_count == XL_BANS && g->server->bans[XL_BANS - 1][3] == XL_BANS + 4);
    end_game(g);
}

static xl_vector wanted_place[4];

static void all_stand(game *g) {
    for (int i = 0; i < g->count; i++) {
        xl_player_state state = walker(i, 0);
        state.position = wanted_place[i];
        memset(&state.velocity, 0, sizeof state.velocity);
        xl_client_set_state(g->people[i].client, &state, (uint32_t)g->net.now);
    }
}

static void has_near_messages(void) {
    game *const g = start(3);
    memset(wanted_place, 0, sizeof wanted_place);
    wanted_place[1].x = 15.0F;
    wanted_place[2].x = 60.0F;
    g->every_step = all_stand;
    xl_server_set_rule(g->server, XL_RULE_CHAT, 20);
    run(g, 300);
    xl_client_chat(g->people[0].client, "Anybody here?");
    run(g, 100);
    CHECK(g->people[0].chats == 1 && g->people[1].chats == 1 && g->people[2].chats == 0);
    xl_client_chat(g->people[0].client, "/me waves");
    run(g, 100);
    CHECK(strcmp(g->people[1].last, "* Player 0 waves") == 0 && g->people[2].chats == 0);
    xl_client_chat(g->people[0].client, "/do It rains");
    run(g, 100);
    CHECK(strcmp(g->people[1].last, "* It rains - Player 0") == 0 && g->people[1].event.player == XL_NOBODY);
    xl_client_chat(g->people[0].client, "/ooc brb");
    run(g, 100);
    CHECK(strcmp(g->people[2].last, "(( brb ))") == 0 && g->people[2].event.player == 0);
    run(g, 1000);
    xl_client_chat(g->people[0].client, "/help");
    xl_client_chat(g->people[1].client, "/me");
    run(g, 100);
    CHECK(g->people[2].chats == 1 && g->people[0].last[0] == '/' && g->people[1].last[0] == '/');
    xl_server_set_rule(g->server, XL_RULE_CHAT, 0);
    xl_client_chat(g->people[0].client, "Hello?");
    run(g, 100);
    CHECK(g->people[2].chats == 1 && strcmp(g->people[0].last, "Messages are off here.") == 0);
    end_game(g);
}

/* --- Voices --- */

static void talk(game *g, int from, xl_way way, int pieces) {
    uint8_t bytes[164];
    memset(bytes, from, sizeof bytes);
    for (int i = 0; i < pieces; i++) {
        xl_client_talk(g->people[from].client, way, bytes, sizeof bytes);
        run(g, 20);
    }
    run(g, 60);
}

static void forget_voices(game *g) {
    for (int i = 0; i < g->count; i++) {
        g->people[i].voices = 0;
    }
}

static void forwards_voices(void) {
    game *const g = start(4);
    memset(wanted_place, 0, sizeof wanted_place);
    wanted_place[1].x = 15.0F;
    wanted_place[2].x = 60.0F;
    wanted_place[3].x = 16.0F;
    g->every_step = all_stand;
    for (int i = 0; i < 3; i++) { /* the last one does not listen */
        xl_client_listen(g->people[i].client, 1, i == 1 ? 0 : 4);
    }
    run(g, 300);
    talk(g, 0, XL_NEAR, 20);
    CHECK(g->people[1].voices == 20 && g->people[2].voices == 0 && g->people[3].voices == 0);
    CHECK(g->people[0].voices == 0 && g->people[1].event.player == 0 && g->people[1].event.size == 164);
    CHECK(g->people[1].event.other == XL_NEAR && g->people[1].event.number == 19);
    talk(g, 0, XL_RADIO, 20); /* the one on the channel, and the one who stands near */
    CHECK(g->people[1].voices == 40 && g->people[1].event.other == XL_NEAR);
    CHECK(g->people[2].voices == 20 && g->people[2].event.other == XL_RADIO && g->people[3].voices == 0);
    run(g, 20000); /* they still listen, as they say so again and again */
    forget_voices(g);
    talk(g, 0, XL_NEAR, 5);
    CHECK(g->people[1].voices == 5);

    xl_server_set_rule(g->server, XL_RULE_RADIO, 0);
    talk(g, 0, XL_RADIO, 5);
    CHECK(g->people[1].voices == 5 && g->people[2].voices == 0);
    xl_server_set_rule(g->server, XL_RULE_VOICE, XL_EVERYBODY);
    talk(g, 0, XL_NEAR, 5);
    CHECK(g->people[1].voices == 10 && g->people[2].voices == 5);
    xl_server_set_rule(g->server, XL_RULE_VOICE, 0);
    talk(g, 0, XL_NEAR, 5);
    CHECK(g->people[1].voices == 10);
    xl_server_set_rule(g->server, XL_RULE_VOICE, 40);
    xl_server_command(g->server, XL_COMMAND_SILENCE, 0, 1, "");
    talk(g, 0, XL_NEAR, 5);
    CHECK(g->people[1].voices == 10);
    xl_server_command(g->server, XL_COMMAND_SILENCE, 0, 0, "");
    xl_client_listen(g->people[1].client, 0, 0);
    run(g, 100);
    talk(g, 0, XL_NEAR, 5);
    CHECK(g->people[1].voices == 10);

    /* Not more than somebody can say. */
    xl_client_listen(g->people[1].client, 1, 0);
    run(g, 1100);
    forget_voices(g);
    for (int i = 0; i < 400; i++) {
        const uint8_t one[4] = {1, 2, 3, 4};
        xl_client_talk(g->people[0].client, XL_NEAR, one, sizeof one);
    }
    run(g, 100);
    CHECK(g->people[1].voices > 0 && g->people[1].voices <= 70);
    xl_client_talk(g->people[0].client, XL_NEAR, "", 0);
    end_game(g);
}

static void all_in_a_row(game *g) {
    for (int i = 0; i < g->count; i++) {
        xl_player_state state = walker(i, 0);
        memset(&state.position, 0, sizeof state.position);
        state.position.x = (float)i;
        xl_client_set_state(g->people[i].client, &state, (uint32_t)g->net.now);
    }
}

/* When all speak at the same time, one hears the nearest ones. */
static void hears_the_nearest(void) {
    game *const g = start(20);
    const uint8_t bytes[164] = {1};
    int heard[XL_MOST_PLAYERS] = {0};
    g->every_step = all_in_a_row;
    for (int i = 0; i < 20; i++) {
        xl_client_listen(g->people[i].client, 1, 0);
    }
    run(g, 1500);
    for (int t = 0; t < 50; t++) {
        for (int i = 19; i > 0; i--) { /* those far away first */
            const int before = g->people[0].voices;
            xl_client_talk(g->people[i].client, XL_NEAR, bytes, sizeof bytes);
            run(g, 0);
            g->net.now += 4;
            deliver(g);
            g->net.now += 4;
            deliver(g);
            heard[i] += t > 25 ? g->people[0].voices - before : 0;
            g->net.now -= 7;
        }
        run(g, 10);
    }
    for (int i = 1; i <= XL_TALKERS; i++) {
        CHECK(heard[i] >= 20);
    }
    for (int i = XL_TALKERS + 3; i < 20; i++) {
        CHECK(heard[i] == 0);
    }
    end_game(g);
}

void test_rules(void) {
    has_words();
    tells_everybody();
    has_its_own_time();
    has_admins();
    stops_guessing();
    remembers_bans();
    has_near_messages();
    forwards_voices();
    hears_the_nearest();
}
