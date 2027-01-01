#include "xl_code.h"

/*
 * Five bits for each letter: the address (32), the port, the password (34) and a check sum, so that a mistyped letter
 * is found at once. Most codes have 16 letters, with 4 bits for how far the port is from XL_PORT and 10 for the sum.
 * Any other port needs 20 letters, with 16 and 18 bits. No I, L, O and U, as people mix them up.
 */
static const char code_letters[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

enum { code_digits = 16, code_long_digits = 20, code_password_digits = XL_CODE_PASSWORD - 1, code_secret_bits = 34 };
enum { code_check_bits = 10, code_long_check_bits = 18, code_bytes = 13 };

/* Returns -1 for none. */
static int code_digit(char letter) {
    if (letter >= 'a' && letter <= 'z') {
        letter = (char)(letter - 'a' + 'A');
    }
    letter = (char)(letter == 'I' || letter == 'L' ? '1' : letter == 'O' ? '0' : letter);
    for (int i = 0; i < 32; i++) {
        if (code_letters[i] == letter) {
            return i;
        }
    }
    return -1;
}

static uint32_t code_check(const uint8_t ip[4], uint64_t rest, int is_long) {
    uint32_t sum = 2166136261U;
    for (int i = 0; i < 4 + (is_long ? 7 : 5); i++) {
        sum = (sum ^ (i < 4 ? ip[i] : (uint8_t)(rest >> (8 * (i - 4))))) * 16777619U;
    }
    if (is_long) {
        return (sum ^ (sum >> 18U)) & ((1U << code_long_check_bits) - 1U);
    }
    return (sum ^ (sum >> 10U) ^ (sum >> 20U)) & ((1U << code_check_bits) - 1U);
}

static void code_put(uint8_t bytes[code_bytes], int *at, uint64_t value, int bits) {
    for (int i = bits - 1; i >= 0; i--, (*at)++) {
        bytes[*at / 8] = (uint8_t)(bytes[*at / 8] | (((value >> i) & 1U) << (7 - (*at % 8))));
    }
}

static uint64_t code_take(const uint8_t bytes[code_bytes], int *at, int bits) {
    uint64_t value = 0;
    for (int i = 0; i < bits; i++, (*at)++) {
        value = (value << 1U) | ((bytes[*at / 8] >> (7 - (*at % 8))) & 1U);
    }
    return value;
}

static void code_write_secret(uint64_t secret, char out[XL_CODE_PASSWORD]) {
    for (int i = 0; i < code_password_digits; i++) {
        out[i] = code_letters[(secret >> (5 * (code_password_digits - 1 - i))) & 31U];
    }
    out[code_password_digits] = '\0';
}

/* Returns 0 for a password of another kind. */
static uint64_t code_read_secret(const char *password) {
    uint64_t secret = 0;
    for (int i = 0; i < code_password_digits; i++) {
        const int digit = password[i] != '\0' ? code_digit(password[i]) : -1;
        if (digit < 0 || code_letters[digit] != password[i]) {
            return 0;
        }
        secret = (secret << 5U) | (uint64_t)digit;
    }
    return password[code_password_digits] == '\0' && (secret >> code_secret_bits) == 0 ? secret : 0;
}

void xl_make_code_password(const uint8_t random[8], char out[XL_CODE_PASSWORD]) {
    uint64_t secret = 0;
    for (int i = 0; i < 8; i++) {
        secret = (secret << 8U) | random[i];
    }
    secret >>= 64 - code_secret_bits;
    code_write_secret(secret != 0 ? secret : 1, out);
}

int xl_write_code(const xl_address *address, const char *password, char out[XL_CODE]) {
    const int step = address->port - XL_PORT;
    const int is_long = step < 0 || step >= XL_CODE_PORTS;
    uint8_t bytes[code_bytes] = {0};
    int bit = 0;
    int at = 0;
    out[0] = '\0';
    if (address->port == 0) {
        return 0;
    }
    const uint64_t port = (uint64_t)(is_long ? address->port : step);
    const uint64_t rest = (port << code_secret_bits) | code_read_secret(password);
    for (int i = 0; i < 4; i++) {
        code_put(bytes, &bit, address->ip[i], 8);
    }
    code_put(bytes, &bit, rest, code_secret_bits + (is_long ? 16 : 4));
    code_put(bytes, &bit, code_check(address->ip, rest, is_long), is_long ? code_long_check_bits : code_check_bits);
    bit = 0;
    for (int i = 0; i < (is_long ? code_long_digits : code_digits); i++) {
        if (i > 0 && i % 4 == 0) {
            out[at++] = '-';
        }
        out[at++] = code_letters[code_take(bytes, &bit, 5)];
    }
    out[at] = '\0';
    return 1;
}

int xl_read_code(const char *text, xl_address *address, char password[XL_CODE_PASSWORD]) {
    uint8_t bytes[code_bytes] = {0};
    uint8_t ip[4];
    int digits = 0;
    int bit = 0;
    for (; *text != '\0'; text++) {
        if (*text == '-' || *text == ' ') {
            continue;
        }
        const int digit = code_digit(*text);
        if (digit < 0 || digits == code_long_digits) {
            return 0;
        }
        code_put(bytes, &bit, (uint64_t)digit, 5);
        digits++;
    }
    const int is_long = digits == code_long_digits;
    bit = 0;
    for (int i = 0; i < 4; i++) {
        ip[i] = (uint8_t)code_take(bytes, &bit, 8);
    }
    const uint64_t rest = code_take(bytes, &bit, code_secret_bits + (is_long ? 16 : 4));
    const uint64_t check = code_take(bytes, &bit, is_long ? code_long_check_bits : code_check_bits);
    const int place = (int)(rest >> code_secret_bits);
    const uint64_t secret = rest & (((uint64_t)1 << code_secret_bits) - 1U);
    const int is_port = is_long ? place > 0 : place < XL_CODE_PORTS;
    if ((!is_long && digits != code_digits) || code_check(ip, rest, is_long) != check || !is_port || ip[0] == 0 ||
        ip[0] >= 224) {
        return 0;
    }
    for (int i = 0; i < 4; i++) {
        address->ip[i] = ip[i];
    }
    address->port = (uint16_t)(is_long ? place : XL_PORT + place);
    password[0] = '\0';
    if (secret != 0) {
        code_write_secret(secret, password);
    }
    return 1;
}
