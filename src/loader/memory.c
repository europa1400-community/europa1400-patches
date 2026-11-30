#include "memory.h"
#include <string.h>

#ifdef E1400PATCH_TESTING
static int g_fail_operation;
static unsigned g_fail_nth;
static int g_fail_repeat;
__declspec(dllexport) void __cdecl e1400_test_fail_operation(int operation, unsigned nth)
{
    g_fail_operation = operation;
    g_fail_nth = nth & 0x7fffffffu;
    g_fail_repeat = (nth & 0x80000000u) != 0;
}
int e1400_test_should_fail(int operation)
{
    if (operation != g_fail_operation) return 0;
    if (!g_fail_nth) return g_fail_repeat;
    return --g_fail_nth == 0;
}
#endif

int e1400_memory_read(const void *address, void *out, size_t size)
{
    SIZE_T copied = 0;
    return ReadProcessMemory(GetCurrentProcess(), address, out, size, &copied) && copied == size;
}

void e1400_changes_fatal(const char *operation)
{
    e1400_log("fatal: cannot restore %s; terminating instead of running a partially patched process", operation);
    e1400_log_close();
    TerminateProcess(GetCurrentProcess(), ERROR_DLL_INIT_FAILED);
    /* TerminateProcess does not return on success. */
    ExitProcess(ERROR_DLL_INIT_FAILED);
}

E1400Result e1400_memory_write(void *address, const void *bytes, size_t size)
{
    SYSTEM_INFO system;
    uintptr_t first, last;
    DWORD old[2], ignored;
    unsigned changed = 0, pages;
    SIZE_T copied = 0;
    E1400Result result = E1400_OK;
    if (!address || !bytes || !size || size > 16 || (uintptr_t)address > UINTPTR_MAX - size)
        return E1400_ERROR_ARGUMENT;
    GetSystemInfo(&system);
    first = (uintptr_t)address / system.dwPageSize * system.dwPageSize;
    last = ((uintptr_t)address + size - 1) / system.dwPageSize * system.dwPageSize;
    pages = first == last ? 1 : 2;
    for (unsigned i = 0; i < pages; i++) {
        if (e1400_test_should_fail(1) || !VirtualProtect((void *)(first + i * system.dwPageSize),
                system.dwPageSize, PAGE_EXECUTE_READWRITE, &old[i])) {
            result = E1400_ERROR_PROTECTION;
            goto restore;
        }
        changed++;
    }
    if (e1400_test_should_fail(2) || !WriteProcessMemory(GetCurrentProcess(), address, bytes, size, &copied) || copied != size)
        result = E1400_ERROR_WRITE;
    if (e1400_memory_flush(address, size) && !result) result = E1400_ERROR_CACHE;
restore:
    while (changed) {
        unsigned i = --changed;
        void *page = (void *)(first + i * system.dwPageSize);
        if (e1400_test_should_fail(4) || !VirtualProtect(page, system.dwPageSize, old[i], &ignored)) {
            /* A transient restore error fails the transaction even if retry works. */
            if (!result) result = E1400_ERROR_PROTECTION;
            if (!VirtualProtect(page, system.dwPageSize, old[i], &ignored))
                e1400_changes_fatal("page protections");
        }
    }
    return result;
}

E1400Result e1400_memory_flush(const void *address, size_t size)
{
    return e1400_test_should_fail(3) || !FlushInstructionCache(GetCurrentProcess(), address, size) ? E1400_ERROR_CACHE : E1400_OK;
}

int e1400_memory_protections(const void *address, size_t size, DWORD out[2])
{
    SYSTEM_INFO system;
    MEMORY_BASIC_INFORMATION info;
    uintptr_t first, last;
    GetSystemInfo(&system);
    first = (uintptr_t)address / system.dwPageSize * system.dwPageSize;
    last = ((uintptr_t)address + size - 1) / system.dwPageSize * system.dwPageSize;
    if (!size || size > 32 || (uintptr_t)address > UINTPTR_MAX - size) return 0;
    for (unsigned i = 0; i < (first == last ? 1u : 2u); i++) {
        if (!VirtualQuery((void *)(first + i * system.dwPageSize), &info, sizeof(info))) return 0;
        out[i] = info.Protect;
    }
    return 1;
}

E1400Result e1400_memory_restore_protections(void *address, size_t size, const DWORD old[2])
{
    SYSTEM_INFO system;
    MEMORY_BASIC_INFORMATION info;
    uintptr_t first, last;
    DWORD ignored;
    E1400Result result = E1400_OK;
    GetSystemInfo(&system);
    first = (uintptr_t)address / system.dwPageSize * system.dwPageSize;
    last = ((uintptr_t)address + size - 1) / system.dwPageSize * system.dwPageSize;
    for (unsigned i = 0; i < (first == last ? 1u : 2u); i++) {
        void *page = (void *)(first + i * system.dwPageSize);
        if (!VirtualQuery(page, &info, sizeof(info))) e1400_changes_fatal("hook page query");
        if (info.Protect != old[i]) {
            result = E1400_ERROR_PROTECTION;
            if (!VirtualProtect(page, system.dwPageSize, old[i], &ignored)) e1400_changes_fatal("hook page protections");
        }
    }
    return result;
}
