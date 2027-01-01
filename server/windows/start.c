/* What the compiler's own library does when a DLL is loaded. */
int _fltused;

int __stdcall start(void *self, unsigned long why, void *reserved) {
    (void)self;
    (void)why;
    (void)reserved;
    return 1;
}
