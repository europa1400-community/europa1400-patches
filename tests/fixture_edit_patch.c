/* A third-party-style API v2 consumer. Deliberately ignores registration errors
 * in rejection cases: the loader, not the mod, must enforce atomic failure. */
#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include "e1400patch/patch_api.h"

_Static_assert(E1400_PATCH_API_V1_SIZE == 48, "v1 ABI prefix changed");
_Static_assert(sizeof(E1400MemoryEdit) == 32, "x86 request ABI changed");
static const E1400PatchApi *saved_api;
static E1400MemoryEdit saved_edit;
static E1400Result observed;
static int (__cdecl *original_add)(int, int);
static DWORD WINAPI ticks(void) { return 4242; }
static int __cdecl add(int a, int b) { return original_add(a, b) + 100; }
E1400_PATCH_EXPORT E1400Result __cdecl fixture_result(void) { return observed; }
E1400_PATCH_EXPORT E1400Result __cdecl fixture_late_edit(void)
{
    return saved_api->edit_memory(saved_api, &saved_edit);
}

E1400_PATCH_EXPORT int __cdecl e1400_patch_apply(const E1400PatchApi *api, E1400Target target)
{
    E1400MemoryEdit edit = {0};
    unsigned char replacement[16], before[16];
    void *original_ticks;
    const unsigned char *address;
    char mode[64], site[64];
    if (api->api_version < 2 || api->struct_size < offsetof(E1400PatchApi, result_string) + sizeof(api->result_string))
        return 99;
    strcpy(mode, api->setting(api, "mode", "success"));
    strcpy(site, api->setting(api, "site", "edit_cells"));
    if (!strcmp(mode, "relocation_probe")) {
        saved_api = api;
        saved_edit.struct_size = sizeof(saved_edit);
        saved_edit.symbol = "edit_pointer";
        saved_edit.replacement = "replacement";
        observed = api->symbol(target, "edit_pointer") ? E1400_OK : E1400_ERROR_SIGNATURE;
        return observed;
    }
    edit.struct_size = sizeof(edit);
    edit.target = target;
    edit.symbol = site;
    edit.offset = (uint32_t)api->setting_int(api, "offset", 0);
    edit.length = (uint32_t)api->setting_int(api, "length", 4);
    edit.expected_hash = (uint32_t)strtoul(api->setting(api, "hash", "0"), NULL, 0);
    memset(replacement, 0x5a, sizeof(replacement));
    edit.replacement = replacement;
    saved_api = api;
    saved_edit = edit;
    /* Retain only safe persistent fields for the out-of-phase probe. */
    saved_edit.symbol = "edit_cells";
    saved_edit.replacement = "replacement";
    if (!strcmp(mode, "hotpatch"))
        if (api->hook(api, target, "hotpatch_entry", (void *)add, (void **)&original_add)) return 93;
    if (!strcmp(mode, "hook_then_edit") || !strcmp(mode, "mixed") || !strcmp(mode, "local_mixed"))
        if (api->hook(api, target, "target_add", (void *)add, (void **)&original_add)) return 90;
    if (!strcmp(mode, "success") || !strcmp(mode, "fail_apply") || !strcmp(mode, "bad_hash") || !strcmp(mode, "mixed") || !strcmp(mode, "late_hook"))
        if (api->hook_import(api, target, "KERNEL32.dll", "GetTickCount", (void *)ticks, &original_ticks)) return 91;
    if (!strcmp(mode, "bad_hash")) edit.expected_hash ^= 1;
    if (!strcmp(mode, "bad_size")) edit.struct_size--;
    if (!strcmp(mode, "future_size")) edit.struct_size += 4;
    if (!strcmp(mode, "bad_flags")) edit.flags = 1;
    if (!strcmp(mode, "wrong_target")) edit.target = E1400_TARGET_GAME;
    if (!strcmp(mode, "null_data")) edit.replacement = NULL;
    if (!strcmp(mode, "bad_data")) edit.replacement = (const void *)1;
    if (!strcmp(mode, "undeclared")) edit.symbol = "edit_pointer";
    if (!strcmp(mode, "local_mixed")) {
        if (api->api_version < 3 || !api->patch_symbol || api->symbol(target, site)) return 95;
        address = api->patch_symbol(api, target, site);
        if (!address) return 96;
    } else {
        address = api->symbol(target, site);
    }
    if (address) memcpy(before, address, sizeof(before));
    observed = api->edit_memory(api, &edit);
    api->log(api, "edit result %ld: %s", (long)observed, api->result_string(observed));
    /* Queueing must not yet affect any byte. */
    if (address && memcmp(before, address, sizeof(before))) return 92;
    if (!strcmp(mode, "overlap")) {
        edit.offset = 2;
        observed = api->edit_memory(api, &edit);
    }
    if (!strcmp(mode, "edit_then_hook"))
        observed = api->hook(api, target, "target_add", (void *)add, (void **)&original_add);
    if (!strcmp(mode, "late_hook"))
        if (api->hook(api, target, "target_add", (void *)add, (void **)&original_add)) return 94;
    if (!strcmp(mode, "external_change") && address) ((unsigned char *)address)[edit.offset] ^= 1;
    memset(replacement, 0, sizeof(replacement)); /* proves loader copied the buffer */
    if (!strcmp(mode, "fail_apply")) return 7;
    return 0;
}
