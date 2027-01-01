#include <stdio.h>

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

int main(void) {
    test_crypto();
    test_link();
    test_bots();
    test_sockets();
    test_host();
    test_code();
    test_router();
    test_homes();
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
