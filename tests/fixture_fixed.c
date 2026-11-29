/* Test module with a fixed base and no relocations, like the game executable: its code in memory equals the file, so the
 * loader can identify it by code hash (text_sha256). */
#include <windows.h>

__declspec(dllexport) __declspec(noinline) int __cdecl fixed_value(int a)
{
    volatile int value = a;
    return value + 7;
}

/* Stand-ins for the game's savegame functions (crashlog test): same calling convention and arguments. */
__declspec(dllexport) __declspec(noinline) int __cdecl fixed_load(const char *path)
{
    volatile int result = path != 0;
    return result;
}

__declspec(dllexport) __declspec(noinline) int __cdecl fixed_save(char *path, char *slot, int flags)
{
    volatile int result = path != 0 && slot != 0 && flags >= 0;
    return result;
}

/* A crash inside the "game" code: write through a null pointer. */
__declspec(dllexport) __declspec(noinline) void __cdecl fixed_crash(void)
{
    volatile int *volatile nowhere = 0;
    *nowhere = 1;
}
