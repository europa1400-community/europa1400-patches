/* Injected successfully, but rejects explicit initialization. */
#include <windows.h>
__declspec(dllexport) DWORD WINAPI e1400_start_game(LPVOID parameter)
{
    (void)parameter;
    return 1;
}
