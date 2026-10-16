// crash_kernel.c - a kernel that crashes on purpose (runtime/tests/crash_game.lua: the error overlay's test of a
// C² kernel's crash). Not a demo.
int peek(const int *p) {
    return p[0];                                   // (NULL: a bad memory access)
}
