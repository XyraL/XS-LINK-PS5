/* The LINK server without a window, for a PC or a VPS. Start it, and everybody in the same network finds the game in
 * their menu. MIT license, see LICENSE. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "console.h"
#include "host.h"

#define PROGRAM_VERSION "1.1"

static int is_for_all; /* friends from anywhere */

static void copy(char *out, size_t room, const char *text) {
    snprintf(out, room, "%s", text);
}

static void show_help(void) {
    say("LINK server " PROGRAM_VERSION "\n\n"
        "  --name <text>      the name of the game that others see\n"
        "  --password <text>  only those who know it can join\n"
        "  --players <1-32>   the most players, 32 without this\n"
        "  --port <number>    38600 without this\n"
        "  --no-pvp           players cannot hurt each other\n"
        "  --practice <0-16>  practice players who do what the first player does\n"
        "  --open             friends from anywhere: asks your router to let them in, and shows a friend code\n"
        "  --settings <file>  reads all of this from a file, with lines like name=My game\n"
        "  --local            only for programs on this computer\n\n"
        "While it runs: list, say <text>, kick <number>, ban <number>, forgive, pvp on, pvp off,\n"
        "practice <0-16>, quit\n");
}

/* Returns 0 for a word that it does not know. */
static int set_option(link_options *out, const char *word, const char *value) {
    if (strcmp(word, "name") == 0) {
        copy(out->name, sizeof out->name, value[0] ? value : "LINK");
    } else if (strcmp(word, "password") == 0) {
        copy(out->password, sizeof out->password, value);
    } else if (strcmp(word, "players") == 0) {
        out->players = atoi(value);
    } else if (strcmp(word, "port") == 0) {
        out->port = atoi(value);
    } else if (strcmp(word, "practice") == 0) {
        out->practice = atoi(value);
    } else if (strcmp(word, "pvp") == 0) {
        out->is_pvp = strcmp(value, "off") != 0;
    } else if (strcmp(word, "open") == 0) {
        is_for_all = strcmp(value, "off") != 0;
    } else {
        return 0;
    }
    return 1;
}

static int read_settings(link_options *out, const char *path) {
    char line[200];
    FILE *const file = fopen(path, "r");
    if (!file) {
        say("There is no file %s.\n", path);
        return 0;
    }
    while (fgets(line, sizeof line, file)) {
        line[strcspn(line, "\r\n")] = '\0';
        char *const value = strchr(line, '=');
        if (line[0] == '#' || line[0] == '\0') {
            continue;
        }
        if (value) {
            *value = '\0';
        }
        if (!value || !set_option(out, line, value + 1)) {
            say("The line \"%s\" in %s is not known.\n", line, path);
            fclose(file);
            return 0;
        }
    }
    fclose(file);
    return 1;
}

static int read_options(int count, char **words, link_options *out) {
    for (int i = 1; i < count; i++) {
        const char *const word = words[i];
        const char *const value = i + 1 < count ? words[i + 1] : "";
        if (strcmp(word, "--no-pvp") == 0) {
            out->is_pvp = 0;
        } else if (strcmp(word, "--local") == 0) {
            out->is_local = 1;
        } else if (strcmp(word, "--open") == 0) {
            is_for_all = 1;
        } else if (strcmp(word, "--settings") == 0) {
            if (!read_settings(out, value)) {
                return 0;
            }
            i++;
        } else if (strncmp(word, "--", 2) == 0 && set_option(out, word + 2, value)) {
            i++;
        } else {
            show_help();
            return 0;
        }
    }
    return 1;
}

/* For somebody who has just opened the program. */
static void ask_options(link_options *out) {
    char line[64];
    say("LINK server " PROGRAM_VERSION "\nPress Enter to keep what is in the brackets.\n\n");
    if (ask("Name of the game [LINK]: ", line, sizeof line) && line[0]) {
        copy(out->name, sizeof out->name, line);
    }
    if (ask("Password [none]: ", line, sizeof line) && line[0]) {
        copy(out->password, sizeof out->password, line);
    }
    say("\n");
}

static void show_players(void) {
    link_player player;
    for (int i = 0; i < XL_MOST_PLAYERS; i++) {
        if (link_get(i, &player)) {
            say("%2d  %-23s %4d ms  %s%s\n", i, player.name, (int)player.ping, player.menu,
                player.is_leader ? "  (time and weather)" : "");
        }
    }
    if (link_count() == 0) {
        say("Nobody is here.\n");
    }
}

static void show_events(int most_players) {
    link_event event;
    link_player player;
    while (link_next(&event)) {
        if (event.kind == XL_EVENT_JOINED) {
            link_get(event.player, &player);
            say("+ %s (%s%s%s). %d of %d players\n", event.name, player.menu, player.address[0] ? ", " : "",
                player.address, (int)link_count(), most_players);
        } else if (event.kind == XL_EVENT_LEFT) {
            say("- %s: %s. %d of %d players\n", event.name, xl_reason_text((xl_reason)event.reason), (int)link_count(),
                most_players);
        } else {
            say("%s: %s\n", event.name, event.text);
        }
    }
}

static void show_way(const link_options *chosen) {
    static int32_t before;
    static char code_before[XL_CODE];
    char code[XL_CODE];
    const int32_t way = link_get_way(code);
    if (way == before && strcmp(code, code_before) == 0) {
        return;
    }
    before = way;
    copy(code_before, sizeof code_before, code);
    if (way == LINK_WAY_ASKING) {
        say("Asking your router to let friends in...\n");
    } else if (way == LINK_WAY_OPEN) {
        say("Friend code: %s\nFriends pick \"Join with a friend code\" in LINK, wherever they live.\n", code);
    } else if (way == LINK_WAY_SHARED) {
        say("Your internet provider gives you no address of your own, so friends can not reach you.\n");
    } else if (way == LINK_WAY_NO_ANSWER || way == LINK_WAY_REFUSED) {
        say("Your router %s. Turn on UPnP in its settings, or open UDP port %d there.\n",
            way == LINK_WAY_REFUSED ? "does not let friends in" : "does not answer", (int)chosen->port);
    }
}

/* Returns 0 to stop. */
static int obey(const char *line) {
    const char *const rest = strchr(line, ' ');
    const int has_number = rest && rest[1] >= '0' && rest[1] <= '9';
    const int number = has_number ? atoi(rest + 1) : -1;
    if (strcmp(line, "quit") == 0 || strcmp(line, "exit") == 0) {
        return 0;
    }
    if (strcmp(line, "list") == 0) {
        show_players();
    } else if (strncmp(line, "say ", 4) == 0) {
        link_say(line + 4);
    } else if (strncmp(line, "kick ", 5) == 0 && has_number) {
        link_kick(number);
    } else if (strncmp(line, "ban ", 4) == 0 && has_number) {
        link_ban(number);
    } else if (strcmp(line, "forgive") == 0) {
        say("%d can come back.\n", (int)link_bans());
        link_forgive();
    } else if (strcmp(line, "pvp on") == 0 || strcmp(line, "pvp off") == 0) {
        link_set_pvp(line[5] == 'n');
        say("Players %s hurt each other.\n", line[5] == 'n' ? "can" : "cannot");
    } else if (strncmp(line, "practice ", 9) == 0 && has_number) {
        link_set_practice(number);
    } else if (line[0] != '\0') {
        say("list, say <text>, kick <number>, ban <number>, forgive, pvp on, pvp off, practice <0-16>, quit\n");
    }
    return 1;
}

int main(int count, char **words) {
    link_options chosen = {"LINK", "", XL_PORT, XL_MOST_PLAYERS, 0, 1, 0};
    char line[200];
    char address[24];
    if (!read_options(count, words, &chosen)) {
        return 2;
    }
    if (count == 1 && has_reader()) {
        ask_options(&chosen);
    }
    if (is_for_all && !chosen.password[0]) {
        link_make_password(chosen.password); /* it is in the code */
    }
    switch (link_start(&chosen)) {
    case LINK_GOOD:
        break;
    case LINK_PORT_IN_USE:
        say("Port %d is in use. Is the server running already?\n", (int)chosen.port);
        return 1;
    case LINK_NO_RANDOM:
        say("This system has no random numbers.\n");
        return 1;
    default:
        show_help();
        return 2;
    }
    if (chosen.is_local) {
        say("\"%s\" runs at 127.0.0.1:%d, only for this computer.\n", chosen.name, (int)chosen.port);
    } else if (link_address(address)) {
        say("\"%s\" runs at %s. Others in this network find it in the menu.\n", chosen.name, address);
    } else {
        say("\"%s\" runs, but this computer has no network.\n", chosen.name);
    }
    say("Type list, say <text> or quit.\n");
    if (is_for_all && !chosen.is_local) {
        link_open(0);
    }
    do {
        link_step();
        show_events(chosen.players);
        show_way(&chosen);
        pause_for(5);
    } while (!read_line(line, sizeof line) || obey(line));
    link_stop();
    for (int i = 0; i < 200 && link_get_way(line) == LINK_WAY_CLOSING; i++) {
        link_step();
        pause_for(10);
    }
    say("Stopped.\n");
    return 0;
}
