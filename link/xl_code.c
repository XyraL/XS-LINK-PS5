#include "xl_code.h"

/*
 * 80 bits, five for each letter: the address (32), how far the port is from XL_PORT (4), the password (34) and a check
 * sum (10), so that a mistyped letter is found at once. No I, L, O and U, as people mix them up.
 */
static const char code_letters[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

enum { code_digits = 16, code_password_digits = XL_CODE_PASSWORD - 1, code_secret_bits = 34, code_check_bits = 10 };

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

static uint32_t code_check(const uint8_t ip[4], uint64_t rest) {
    uint32_t sum = 2166136261U;
    for (int i = 0; i < 4 + 5; i++) {
        sum = (sum ^ (i < 4 ? ip[i] : (uint8_t)(rest >> (8 * (i - 4))))) * 16777619U;
    }
    return (sum ^ (sum >> 10U) ^ (sum >> 20U)) & ((1U << code_check_bits) - 1U);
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
    out[0] = '\0';
    if (step < 0 || step >= XL_CODE_PORTS) {
        return 0;
    }
    uint64_t rest = ((uint64_t)step << code_secret_bits) | code_read_secret(password);
    rest = (rest << code_check_bits) | code_check(address->ip, rest);
    uint8_t bytes[10];
    for (int i = 0; i < 10; i++) {
        bytes[i] = i < 4 ? address->ip[i] : (uint8_t)(rest >> (8 * (9 - i)));
    }
    int at = 0;
    for (int i = 0; i < code_digits; i++) {
        int digit = 0;
        for (int bit = i * 5; bit < (i + 1) * 5; bit++) {
            digit = (digit << 1) | ((bytes[bit / 8] >> (7 - (bit % 8))) & 1);
        }
        if (i > 0 && i % 4 == 0) {
            out[at++] = '-';
        }
        out[at++] = code_letters[digit];
    }
    out[at] = '\0';
    return 1;
}

int xl_read_code(const char *text, xl_address *address, char password[XL_CODE_PASSWORD]) {
    uint8_t bytes[10] = {0};
    int digits = 0;
    for (; *text != '\0'; text++) {
        if (*text == '-' || *text == ' ') {
            continue;
        }
        const int digit = code_digit(*text);
        if (digit < 0 || digits == code_digits) {
            return 0;
        }
        for (int i = 0; i < 5; i++) {
            const int bit = (digits * 5) + i;
            bytes[bit / 8] = (uint8_t)(bytes[bit / 8] | (((digit >> (4 - i)) & 1) << (7 - (bit % 8))));
        }
        digits++;
    }
    uint64_t rest = 0;
    for (int i = 4; i < 10; i++) {
        rest = (rest << 8U) | bytes[i];
    }
    const uint32_t check = (uint32_t)rest & ((1U << code_check_bits) - 1U);
    rest >>= code_check_bits;
    const int step = (int)(rest >> code_secret_bits);
    const uint64_t secret = rest & (((uint64_t)1 << code_secret_bits) - 1U);
    if (digits != code_digits || code_check(bytes, rest) != check || step >= XL_CODE_PORTS || bytes[0] == 0 ||
        bytes[0] >= 224) {
        return 0;
    }
    for (int i = 0; i < 4; i++) {
        address->ip[i] = bytes[i];
    }
    address->port = (uint16_t)(XL_PORT + step);
    password[0] = '\0';
    if (secret != 0) {
        code_write_secret(secret, password);
    }
    return 1;
}
