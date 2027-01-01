#include "xl_rules.h"

#include <string.h>

/* The words of a rule have as many as it has values, from 0 on. */
static const char *const off_on[] = {"off", "on"};
static const char *const on_off[] = {"on", "off"};
static const char *const name_words[] = {"own", "near", "off"};
static const char *const mark_words[] = {"own", "off"};
static const char *const street_words[] = {"own", "empty", "few", "usual"};
static const char *const time_words[] = {"player", "runs", "still"};
static const char *const car_words[] = {"usual", "fast", "crazy"};
static const char *const ammo_words[] = {"usual", "endless"};
static const char *const weather_words[] = {"changes", "sunny", "clear",   "clouds",    "overcast",
                                            "dark",    "misty", "fog",     "drizzle",   "shower",
                                            "rain",    "storm", "thunder", "hurricane", "sandstorm"};

static const uint32_t weathers[XL_WEATHERS] = {
    0x614a1f91, 0x36a83d84, 0x30fdaf5c, 0xbb898d2d, 0x19d4f1d9, 0x5974e8e5, 0xd61bde01,
    0x995c7f44, 0xe72679d5, 0x54a69840, 0xb677829f, 0x7c1c4a13, 0x320d0951, 0xb17f6111,
};

static const xl_rule_info no_rule = {"", 0, 0, 0, 0};
static const xl_rule_info rules[XL_RULES] = {
    {"damage", 0, 300, 100, 0},
    {"voice", 0, XL_EVERYBODY, 40, 0},
    {"radio", 0, 1, 1, off_on},
    {"chat", 0, XL_EVERYBODY, XL_EVERYBODY, 0},
    {"names", 0, 2, 0, name_words},
    {"marks", 0, 1, 0, mark_words},
    {"police", 0, 1, 0, on_off},
    {"guns", 0, 1, 0, on_off},
    {"streets", 0, 3, 0, street_words},
    {"time", 0, 2, 0, time_words},
    {"clock", 0, 1439, 720, 0},
    {"day", 10, 1440, 120, 0},
    {"weather", 0, XL_WEATHERS, 0, weather_words},
    {"limit", 0, 500, 0, 0},
    {"jump", 0, 20, 0, 0},
    {"run", 1, 5, 1, 0},
    {"cars", 0, 2, 0, car_words},
    {"ammo", 0, 1, 0, ammo_words},
    {"death", 0, 1, 0, on_off},
    {"speed", 25, 100, 100, 0},
};

const xl_rule_info *xl_rule_about(int rule) {
    return rule >= 0 && rule < XL_RULES ? &rules[rule] : &no_rule;
}

int xl_rule_named(const char *key) {
    for (int i = 0; i < XL_RULES; i++) {
        if (strcmp(rules[i].key, key) == 0) {
            return i;
        }
    }
    return -1;
}

/* Returns where it ends, or 0 when it does not start with a digit or is too large. */
static const char *read_digits(const char *text, uint32_t *out) {
    const char *at = text;
    uint32_t value = 0;
    for (; *at >= '0' && *at <= '9'; at++) {
        value = (value * 10) + (uint32_t)(*at - '0');
        if (at - text >= 5) {
            return 0;
        }
    }
    *out = value;
    return at == text ? 0 : at;
}

int xl_read_rule(int rule, const char *text, uint16_t *value) {
    const xl_rule_info *const about = xl_rule_about(rule);
    uint32_t number = 0;
    uint32_t minutes = 0;
    for (int i = 0; about->words && i <= about->most; i++) {
        if (strcmp(about->words[i], text) == 0) {
            *value = (uint16_t)i;
            return 1;
        }
    }
    if ((rule == XL_RULE_VOICE || rule == XL_RULE_CHAT) && strcmp(text, "everybody") == 0) {
        *value = XL_EVERYBODY;
        return 1;
    }
    if (about->least == 0 && !about->words && strcmp(text, "off") == 0 && rule != XL_RULE_CLOCK) {
        *value = 0;
        return 1;
    }
    const char *end = read_digits(text, &number);
    if (end && *end == ':' && rule == XL_RULE_CLOCK) {
        end = read_digits(end + 1, &minutes);
        if (number > 23 || minutes > 59) {
            return 0;
        }
        number = (number * 60) + minutes;
    }
    if (!end || *end != '\0' || number < about->least || number > about->most || about->key[0] == '\0') {
        return 0;
    }
    *value = (uint16_t)number;
    return 1;
}

static char *write_digits(char *out, uint32_t value, int least) {
    char digits[10];
    int count = 0;
    do {
        digits[count++] = (char)('0' + (value % 10));
        value /= 10;
    } while (value != 0 || count < least);
    while (count > 0) {
        *out++ = digits[--count];
    }
    *out = '\0';
    return out;
}

void xl_write_rule(int rule, uint16_t value, char *out) {
    const xl_rule_info *const about = xl_rule_about(rule);
    const char *word = about->words && value <= about->most ? about->words[value] : 0;
    if ((rule == XL_RULE_VOICE || rule == XL_RULE_CHAT) && value >= XL_EVERYBODY) {
        word = "everybody";
    }
    if (word) {
        memcpy(out, word, strlen(word) + 1);
    } else if (rule == XL_RULE_CLOCK) {
        out = write_digits(out, value / 60, 2);
        *out++ = ':';
        write_digits(out, value % 60, 2);
    } else {
        write_digits(out, value, 1);
    }
}

uint32_t xl_weather(int number) {
    return number >= 1 && number <= XL_WEATHERS ? weathers[number - 1] : 0;
}
