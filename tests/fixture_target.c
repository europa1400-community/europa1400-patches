/* Test target module: stands in for server.dll in the tests (no game files needed). */
#include <windows.h>

__declspec(dllexport) __declspec(noinline) int __cdecl target_add(int a, int b)
{
    volatile int sum = a;
    sum += b;
    return sum;
}

__declspec(dllexport) __declspec(noinline) int __cdecl target_mul(int a, int b)
{
    volatile int product = a;
    product *= b;
    return product;
}

__declspec(dllexport) DWORD __cdecl target_ticks(void)
{
    return GetTickCount();
}

/* Source-built data sites for API v2 tests; no game content. */
__declspec(dllexport) unsigned char edit_cells[32] = {0x11, 0x22, 0x33, 0x44};
__declspec(dllexport) unsigned char *edit_pointer = edit_cells;
#if defined(_MSC_VER)
__declspec(align(4096))
#else
__attribute__((aligned(4096)))
#endif
__declspec(dllexport) unsigned char edit_pages[8192] = {13};

/* Synthetic x86 test code: five NOPs before a one-byte RET, one padding NOP,
 * then non-padding instructions. This exercises MinHook's hot-patch area.
 * These are our own fixture instructions, unrelated to any game binary. */
__declspec(dllexport) unsigned char hotpatch_code[64] = {
    0x90, 0x90, 0x90, 0x90, 0x90, 0xc3, 0x90, 0x40, 0x41, 0x42
};
