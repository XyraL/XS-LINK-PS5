#include <stdio.h>

int checks;
int failures;

void test_crypto(void);
void test_link(void);
void test_bots(void);
void test_sockets(void);
void test_host(void);

int main(void) {
    test_crypto();
    test_link();
    test_bots();
    test_sockets();
    test_host();
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
