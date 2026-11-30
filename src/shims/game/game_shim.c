/* Game shim: dinput8.dll in the game directory. The game executable imports dinput8.dll, so Windows loads this file at
 * process start on every PC (host and clients); it forwards DirectInput8Create to the system's dinput8.dll and attaches the
 * loader (e1400patch\e1400patch.dll) to the game executable.
 *
 * When to attach: not in DllMain (loader lock), and not before the game's own code is runnable. The Steam executables are
 * encrypted on disk (SteamStub) and decrypted in memory by the stub before the game's C runtime starts. The first thing that
 * runtime does is ask for the command line, so the shim watches kernel32!GetCommandLineA and attaches on the first call that
 * comes from the executable's code section. That is the same moment for the GOG executable (not encrypted) and needs no
 * knowledge of any build. If that never happens, the first DirectInput8Create call (from the game, much later) attaches.
 *
 * Fail-safe: without the loader, or if anything fails, the game runs unpatched. Wine/Proton prefer their built-in dinput8;
 * there the shim needs WINEDLLOVERRIDES="dinput8=n,b" (Steam: launch options "WINEDLLOVERRIDES="dinput8=n,b" %command%"). */
#include <windows.h>
#include <intrin.h>
#include <stdio.h>
#include <string.h>

#include "MinHook.h"
#include "e1400core.h"

/* COM types are only passed through (WIN32_LEAN_AND_MEAN leaves them out) */
typedef HRESULT(WINAPI *DirectInput8CreateFn)(HINSTANCE, DWORD, const void *, void **, void *);
typedef LPSTR(WINAPI *GetCommandLineAFn)(void);

static HMODULE g_self;
static DirectInput8CreateFn g_create;
static GetCommandLineAFn g_get_command_line;
static volatile LONG g_attach_state; /* 0 = waiting, 1 = attaching or done */
static const uint8_t *g_code_begin, *g_code_end;

static void shim_note(const char *text)
{
    char path[E1400_PATH];
    FILE *file;
    e1400_module_dir(g_self, path, sizeof(path));
    strncat(path, "\\e1400patch\\logs\\game_shim.log", sizeof(path) - strlen(path) - 1);
    file = fopen(path, "a");
    if (file) {
        fprintf(file, "%s\n", text);
        fclose(file);
    }
    OutputDebugStringA(text);
}

/* Code range of the executable: its first executable section. */
static void find_code_range(void)
{
    const uint8_t *base = (const uint8_t *)GetModuleHandleA(NULL);
    const IMAGE_NT_HEADERS32 *nt = (const IMAGE_NT_HEADERS32 *)(base + ((const IMAGE_DOS_HEADER *)base)->e_lfanew);
    const IMAGE_SECTION_HEADER *section = IMAGE_FIRST_SECTION(nt);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; i++, section++)
        if (section->Characteristics & IMAGE_SCN_MEM_EXECUTE) {
            g_code_begin = base + section->VirtualAddress;
            g_code_end = g_code_begin + section->Misc.VirtualSize;
            return;
        }
}

static void attach_loader(void)
{
    char dir[E1400_PATH], core_path[E1400_PATH], exe[E1400_PATH], note[2 * E1400_PATH];
    HMODULE core;
    E1400AttachFn attach;
    if (InterlockedCompareExchange(&g_attach_state, 1, 0)) return;
    e1400_module_dir(g_self, dir, sizeof(dir));
    e1400_path_join(core_path, sizeof(core_path), dir, "e1400patch\\e1400patch.dll");
    GetModuleFileNameA(NULL, exe, sizeof(exe));
    core = LoadLibraryExA(core_path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    attach = core ? (E1400AttachFn)GetProcAddress(core, E1400_ATTACH_EXPORT) : NULL;
    if (!attach) {
        snprintf(note, sizeof(note), "e1400patch: loader %s unavailable (error %lu), the game runs unpatched", core_path,
                 GetLastError());
        shim_note(note);
        return;
    }
    if (attach(E1400_TARGET_GAME, GetModuleHandleA(NULL), exe))
        shim_note("e1400patch: attaching the loader to the game failed, the game runs unpatched (see logs)");
}

static LPSTR WINAPI watch_command_line(void)
{
    const uint8_t *caller = _ReturnAddress();
    if (!g_attach_state && caller >= g_code_begin && caller < g_code_end) attach_loader();
    return g_get_command_line();
}

static void load_system_dinput8(void)
{
    char path[MAX_PATH];
    HMODULE module;
    if (g_create) return;
    if (!GetSystemDirectoryA(path, MAX_PATH - 16)) return;
    strcat(path, "\\dinput8.dll");
    module = LoadLibraryA(path);
    if (module) g_create = (DirectInput8CreateFn)GetProcAddress(module, "DirectInput8Create");
}

HRESULT WINAPI DirectInput8Create(HINSTANCE instance, DWORD version, const void *riid, void **out, void *outer)
{
    attach_loader();
    load_system_dinput8();
    if (!g_create) return E_FAIL;
    return g_create(instance, version, riid, out, outer);
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = instance;
        DisableThreadLibraryCalls(instance);
        find_code_range();
        /* the hook stays in place for the whole process (removing it from inside the detour is not safe); after the attach
           it only passes calls through */
        if (MH_Initialize() == MH_OK) {
            LPVOID target;
            if (MH_CreateHookApiEx(L"kernel32", "GetCommandLineA", (LPVOID)watch_command_line, (LPVOID *)&g_get_command_line,
                                   &target) == MH_OK)
                MH_EnableHook(target);
        }
    }
    return TRUE;
}
