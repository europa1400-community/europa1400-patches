/* Main must observe the import hook already installed by the launcher. */
#include <windows.h>
#include <stdio.h>
/* A full signature window owned by this fixture, untouched by CRT startup. */
__declspec(dllexport) volatile DWORD startup_values[4] = {7, 0, 0, 0};
int main(void)
{
    FILE *file = fopen("game-result.txt", "w");
    if (!file) return 2;
    fprintf(file, "%lu %lu %lu\n", GetTickCount(), GetCurrentProcessId(), startup_values[0]);
    fclose(file);
    return 0;
}
