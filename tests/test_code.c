#include "../link/xl_code.h"
#include "xl_test.h"

static uint32_t state = 77;

static uint32_t dice(void) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

static void keeps_everything(void) {
    for (int i = 0; i < 2000; i++) {
        uint8_t random[8];
        char password[XL_CODE_PASSWORD];
        char code[XL_CODE];
        char again[XL_CODE_PASSWORD];
        xl_address read;
        const xl_address address = {{(uint8_t)(1 + (dice() % 223)), (uint8_t)dice(), (uint8_t)dice(), (uint8_t)dice()},
                                    (uint16_t)(XL_PORT + (dice() % XL_CODE_PORTS))};
        for (int k = 0; k < 8; k++) {
            random[k] = (uint8_t)dice();
        }
        xl_make_code_password(random, password);
        CHECK(strlen(password) == 7);
        CHECK(xl_write_code(&address, password, code));
        CHECK(strlen(code) == 19 && code[4] == '-' && code[9] == '-' && code[14] == '-');
        CHECK(xl_read_code(code, &read, again));
        CHECK(memcmp(read.ip, address.ip, 4) == 0 && read.port == address.port);
        CHECK(strcmp(again, password) == 0);
    }
}

static void is_easy_to_type(void) {
    const xl_address address = {{81, 2, 69, 142}, XL_PORT};
    char code[XL_CODE];
    char typed[64] = "  ";
    char password[XL_CODE_PASSWORD];
    xl_address read;
    CHECK(xl_write_code(&address, "", code));
    for (int i = 0, at = 2; code[i] != '\0'; i++) {
        const char letter = code[i];
        if (letter != '-') {
            typed[at++] = letter == '0'   ? 'o'
                          : letter == '1' ? 'l'
                          : letter >= 'A' ? (char)(letter - 'A' + 'a')
                                          : letter;
            typed[at++] = ' ';
        }
    }
    CHECK(xl_read_code(typed, &read, password));
    CHECK(memcmp(read.ip, address.ip, 4) == 0 && read.port == XL_PORT && password[0] == '\0');
}

static void finds_mistakes(void) {
    static const char letters[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
    const uint8_t random[8] = {9, 8, 7, 6, 5, 4, 3, 2};
    const xl_address address = {{81, 2, 69, 142}, XL_PORT + 3};
    char password[XL_CODE_PASSWORD];
    char code[XL_CODE];
    char typed[XL_CODE];
    xl_address read;
    int missed = 0;
    int tried = 0;
    xl_make_code_password(random, password);
    xl_write_code(&address, password, code);
    for (int i = 0; i < XL_CODE - 1; i++) {
        for (int k = 0; code[i] != '-' && k < 32; k++) {
            if (letters[k] != code[i]) {
                memcpy(typed, code, sizeof typed);
                typed[i] = letters[k];
                tried++;
                missed += xl_read_code(typed, &read, password);
            }
        }
    }
    CHECK(tried == 16 * 31);
    CHECK(missed <= 3); /* one of 1024 */
    CHECK(!xl_read_code("", &read, password));
    CHECK(!xl_read_code("7KQF", &read, password));
    CHECK(!xl_read_code("192.168.0.5", &read, password));
    CHECK(!xl_read_code("0000-0000-0000-0000", &read, password));
    CHECK(!xl_read_code("UUUU-UUUU-UUUU-UUUU", &read, password));
    memcpy(typed, code, sizeof typed);
    typed[18] = '\0';
    CHECK(!xl_read_code(typed, &read, password)); /* one letter is missing */
}

static void knows_its_own_passwords(void) {
    const xl_address address = {{81, 2, 69, 142}, XL_PORT};
    const xl_address other = {{81, 2, 69, 142}, 1234};
    static const char *const own[] = {"hunter2", "pass word", "ABC",     "ABCDEFGH",
                                      "ZZZZZZZ", "0000000",   "abcdefg", "ILOUILO"};
    const uint8_t none[8] = {0};
    char code[XL_CODE];
    char password[XL_CODE_PASSWORD];
    xl_address read;
    for (size_t i = 0; i < sizeof own / sizeof own[0]; i++) {
        CHECK(xl_write_code(&address, own[i], code));
        CHECK(xl_read_code(code, &read, password) && password[0] == '\0');
    }
    CHECK(!xl_write_code(&other, "", code) && code[0] == '\0');
    xl_make_code_password(none, password);
    CHECK(strcmp(password, "0000001") == 0);
}

void test_code(void) {
    keeps_everything();
    is_easy_to_type();
    finds_mistakes();
    knows_its_own_passwords();
}
