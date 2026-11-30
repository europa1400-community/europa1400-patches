/* Native x86 launch bridge. No game file is changed. The primary thread stays
 * suspended until both LoadLibraryW and the loader's explicit initialization
 * entry point complete. Initialization never runs under DllMain's loader lock. */
#include <windows.h>
#include <psapi.h>
#include <shellapi.h>
#include <stdint.h>
#include <stdio.h>
#include <wchar.h>

#define PATH_CAP 32768
#define CALL_TIMEOUT 30000

/* Resolve system exports against their actual owning module in the child.
 * GetProcAddress may return a forwarded export in KernelBase rather than kernel32. */
static LPTHREAD_START_ROUTINE remote_system_export(HANDLE process, FARPROC address)
{
    HMODULE owner = NULL;
    wchar_t path[PATH_CAP], remote[PATH_CAP];
    MEMORY_BASIC_INFORMATION region;
    uintptr_t cursor = 0;
    void *previous = NULL;
    if (!address || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)address, &owner) ||
        !GetMappedFileNameW(GetCurrentProcess(), owner, path, PATH_CAP)) return NULL;
    /* Before process startup, the PEB loader lists used by Toolhelp are not ready.
     * Inspect image mappings directly instead. Device paths identify the exact
     * same system image, without assuming shared ASLR bases between processes. */
    while (VirtualQueryEx(process, (void *)cursor, &region, sizeof(region))) {
        uintptr_t next = (uintptr_t)region.BaseAddress + region.RegionSize;
        if (region.Type == MEM_IMAGE && region.AllocationBase != previous) {
            previous = region.AllocationBase;
            if (GetMappedFileNameW(process, region.AllocationBase, remote, PATH_CAP) &&
                    !_wcsicmp(remote, path))
                return (LPTHREAD_START_ROUTINE)((uintptr_t)region.AllocationBase +
                    ((uintptr_t)address - (uintptr_t)owner));
        }
        if (next <= cursor) break;
        cursor = next;
    }
    return NULL;
}

static int call_remote(HANDLE process, LPTHREAD_START_ROUTINE function, void *parameter, DWORD *code)
{
    HANDLE thread;
    DWORD wait;
    if (!function) { SetLastError(ERROR_PROC_NOT_FOUND); return -1; }
    thread = CreateRemoteThread(process, NULL, 0, function, parameter, 0, NULL);
    if (!thread) return -1;
    wait = WaitForSingleObject(thread, CALL_TIMEOUT);
    if (wait != WAIT_OBJECT_0) {
        DWORD error = wait == WAIT_TIMEOUT ? ERROR_TIMEOUT : GetLastError();
        CloseHandle(thread);
        SetLastError(error);
        return -1;
    }
    if (!GetExitCodeThread(thread, code)) {
        DWORD error = GetLastError();
        CloseHandle(thread);
        SetLastError(error);
        return -1;
    }
    CloseHandle(thread);
    return 0;
}

/* Match the manager's previous ShellExecute elevation behavior. Only retry when
 * Windows explicitly requires elevation, and never loop after an elevated retry. */
static int launch_elevated(const wchar_t *exe)
{
    static wchar_t self[PATH_CAP], parameters[PATH_CAP + 20];
    SHELLEXECUTEINFOW info = {0};
    DWORD code = 1;
    DWORD length = GetModuleFileNameW(NULL, self, PATH_CAP);
    if (!length || length >= PATH_CAP) return 1;
    swprintf(parameters, PATH_CAP + 20, L"\"%ls\" --elevated", exe);
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
    info.lpVerb = L"runas";
    info.lpFile = self;
    info.lpParameters = parameters;
    info.nShow = SW_HIDE;
    if (!ShellExecuteExW(&info)) {
        fprintf(stderr, "e1400patch: elevation failed (Windows error %lu).\n", GetLastError());
        return 1;
    }
    if (info.hProcess) {
        if (WaitForSingleObject(info.hProcess, INFINITE) == WAIT_OBJECT_0)
            GetExitCodeProcess(info.hProcess, &code);
        CloseHandle(info.hProcess);
    }
    if (code) fputs("e1400patch: elevated launch failed; see e1400patch/logs/e1400patch.log.\n", stderr);
    return code ? 1 : 0;
}

int wmain(int argc, wchar_t **argv)
{
    static wchar_t dll[PATH_CAP], exe[PATH_CAP], directory[PATH_CAP], command[PATH_CAP + 3];
    STARTUPINFOW startup = {0};
    PROCESS_INFORMATION child = {0};
    HMODULE mapped = NULL;
    FARPROC initialize;
    void *remote_path = NULL;
    DWORD length, remote_module, result, error;
    uintptr_t initialize_rva;
    wchar_t *slash;
    const char *stage = "arguments";
    int status = 1;
    SIZE_T bytes;
    if (argc != 2 && !(argc == 3 && !wcscmp(argv[2], L"--elevated"))) {
        fputs("usage: e1400patch-launch.exe <absolute-game-executable>\n", stderr);
        return 2;
    }
    stage = "resolve executable";
    length = GetFullPathNameW(argv[1], PATH_CAP, exe, NULL);
    if (!length || length >= PATH_CAP || wcschr(exe, L'"')) goto failed;
    wcscpy(directory, exe);
    slash = wcsrchr(directory, L'\\');
    if (!slash) { SetLastError(ERROR_BAD_PATHNAME); goto failed; }
    slash[1] = 0;
    stage = "resolve loader";
    length = GetModuleFileNameW(NULL, dll, PATH_CAP);
    if (!length || length >= PATH_CAP) goto failed;
    slash = wcsrchr(dll, L'\\');
    if (!slash || (size_t)(slash - dll) + 17 >= PATH_CAP) {
        SetLastError(ERROR_BAD_PATHNAME); goto failed;
    }
    wcscpy(slash + 1, L"e1400patch.dll");
    /* Map only for export inspection: do not initialize the runtime in the launcher. */
    mapped = LoadLibraryExW(dll, NULL, DONT_RESOLVE_DLL_REFERENCES);
    if (!mapped) goto failed;
    initialize = GetProcAddress(mapped, "e1400_start_game");
    if (!initialize) goto failed;
    initialize_rva = (uintptr_t)initialize - (uintptr_t)mapped;
    FreeLibrary(mapped);
    mapped = NULL;
    swprintf(command, PATH_CAP + 3, L"\"%ls\"", exe);
    startup.cb = sizeof(startup);
    stage = "create suspended game (elevation may be required)";
    if (!CreateProcessW(exe, command, NULL, NULL, FALSE, CREATE_SUSPENDED,
            NULL, directory, &startup, &child)) {
        if (GetLastError() == ERROR_ELEVATION_REQUIRED && argc == 2) return launch_elevated(exe);
        goto failed;
    }
    /* A newly suspended process has not initialized its Win32 imports yet.
     * ntdll is already mapped. Starting a thread lets the OS finish DLL startup;
     * RtlExitUserThread then ends that thread without running application code.
     * Only after this may we enumerate kernel32/KernelBase for LoadLibraryW. */
    stage = "initialize process DLLs";
    if (call_remote(child.hProcess, remote_system_export(child.hProcess,
            GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlExitUserThread")),
            NULL, &result)) goto failed;
    stage = "load patch runtime";
    bytes = (wcslen(dll) + 1) * sizeof(wchar_t);
    remote_path = VirtualAllocEx(child.hProcess, NULL, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remote_path || !WriteProcessMemory(child.hProcess, remote_path, dll, bytes, NULL)) goto failed;
    if (call_remote(child.hProcess, remote_system_export(child.hProcess,
            GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW")),
            remote_path, &remote_module)) goto failed;
    if (!remote_module) { SetLastError(ERROR_DLL_INIT_FAILED); goto failed; }
    VirtualFreeEx(child.hProcess, remote_path, 0, MEM_RELEASE);
    remote_path = NULL;
    stage = "initialize game patches (see e1400patch/logs/e1400patch.log)";
    if (call_remote(child.hProcess,
            (LPTHREAD_START_ROUTINE)((uintptr_t)remote_module + initialize_rva), NULL, &result)) goto failed;
    if (result) { SetLastError(ERROR_DLL_INIT_FAILED); goto failed; }
    stage = "resume game";
    if (ResumeThread(child.hThread) == (DWORD)-1) goto failed;
    status = 0;
    goto cleanup;
failed:
    error = GetLastError();
    fprintf(stderr, "e1400patch: %s failed (Windows error %lu).\n", stage, error);
    /* Never leave an orphan suspended process, or run a partially initialized game. */
    if (child.hProcess) {
        TerminateProcess(child.hProcess, 1);
        WaitForSingleObject(child.hProcess, 5000);
    }
cleanup:
    if (mapped) FreeLibrary(mapped);
    if (remote_path && child.hProcess) VirtualFreeEx(child.hProcess, remote_path, 0, MEM_RELEASE);
    if (child.hThread) CloseHandle(child.hThread);
    if (child.hProcess) CloseHandle(child.hProcess);
    return status;
}
