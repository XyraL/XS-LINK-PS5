/* All tests, or only those that are named: build/tests link voice */
#include <stdio.h>
#include <string.h>

int checks;
int failures;

void test_crypto(void);
void test_link(void);
void test_bots(void);
void test_sockets(void);
void test_host(void);
void test_code(void);
void test_router(void);
void test_homes(void);
void test_rules(void);
void test_voice(void);

static const struct {
    const char *name;
    void (*run)(void);
} tests[] = {
    {"crypto", test_crypto}, {"link", test_link},     {"bots", test_bots},   {"sockets", test_sockets},
    {"host", test_host},     {"code", test_code},     {"router", test_router}, {"homes", test_homes},
    {"rules", test_rules},   {"voice", test_voice},
};

int main(int count, char **names) {
    for (size_t i = 0; i < sizeof tests / sizeof tests[0]; i++) {
        int is_wanted = count < 2;
        for (int name = 1; name < count; name++) {
            is_wanted |= strcmp(names[name], tests[i].name) == 0;
        }
        if (is_wanted) {
            tests[i].run();
        }
    }
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0 || checks == 0;
}
