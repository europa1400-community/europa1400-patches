#include <windows.h>
#include <stdlib.h>
#include "e1400patch/patch_api.h"
static DWORD WINAPI ticks(void) { return 4242; }
E1400_PATCH_EXPORT int __cdecl e1400_patch_apply(const E1400PatchApi *api, E1400Target target)
{
    void *original = NULL;
    DWORD replacement = 99;
    E1400MemoryEdit edit = {0};
    if (target != E1400_TARGET_GAME || api->api_version < 2) return 1;
    if (api->hook_import(api, target, "KERNEL32.dll", "GetTickCount", (void *)ticks, &original)) return 2;
    edit.struct_size = sizeof(edit);
    edit.target = target;
    edit.symbol = "startup_values";
    edit.length = sizeof(replacement);
    edit.expected_hash = (uint32_t)strtoul(api->setting(api, "expected_hash", "0"), NULL, 0);
    edit.replacement = &replacement;
    return api->edit_memory(api, &edit);
}
