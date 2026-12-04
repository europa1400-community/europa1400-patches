/* Native hook regression: independent fixture code and synthetic symbol metadata. */
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "MinHook.h"
#include "e1400core.h"
#include "../patches/shadowfix/shadowfix.c"

static int failures, hooks, calls, hook_result, missing_symbol, completion_logs;
static volatile LONG stored_side = 32;
static unsigned char store_site[16];
static void *hook_target;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

static __declspec(noinline) void __cdecl original(uint32_t size, uint32_t maximum, uint32_t capacity,
                                                uint32_t batch, uint8_t option, char alpha, int32_t side)
{
    ++calls;
    CHECK(size == 64 && maximum == 128 && capacity == 256 && batch == 32);
    CHECK(option == 0xa5 && alpha == 1 && side == 32);
    stored_side = side;
}

static void record_log(const E1400PatchApi *api, const char *format, ...)
{
    char text[256];
    va_list args;
    (void)api;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    if (strstr(text, "room grid side 32 -> 128")) ++completion_logs;
}

static void *symbol(E1400Target target, const char *name)
{
    CHECK(target == E1400_TARGET_GAME && strcmp(name, "shadow_grid_store") == 0);
    return missing_symbol ? NULL : store_site;
}

static int capture(const E1400PatchApi *api, E1400Target target, const char *name,
                   void *replacement, void **trampoline)
{
    (void)api;
    ++hooks;
    CHECK(target == E1400_TARGET_GAME && strcmp(name, "shadow_init") == 0);
    if (hook_result) return hook_result;
    CHECK(MH_CreateHook(hook_target, replacement, trampoline) == MH_OK);
    return 0;
}

int main(int argc, char **argv)
{
    E1400PatchApi api = {0};
    ShadowInit volatile invoke = original; /* Force a real call through the patched entry. */
    LONG *slot = (LONG *)&stored_side;
    E1400Manifest manifest;
    char temp_dir[MAX_PATH], config[MAX_PATH];
    if (argc != 2) return 2;
    CHECK(!e1400_manifest_load(&manifest, argv[1]));
    CHECK(manifest.enabled_default == 1);
    CHECK(GetTempPathA(sizeof(temp_dir), temp_dir));
    CHECK(GetTempFileNameA(temp_dir, "sfx", 0, config));
    CHECK(e1400_manifest_enabled(&manifest, config));
    CHECK(!e1400_ini_set(config, "patches", "shadowfix", "1"));
    CHECK(e1400_manifest_enabled(&manifest, config));
    /* Installing the module is sufficient; ordinary manager Play has no special environment. */
    SetEnvironmentVariableA("E1400_BETTER_SHADOWS", NULL);
    CHECK(GetEnvironmentVariableA("E1400_BETTER_SHADOWS", temp_dir, sizeof(temp_dir)) == 0);
    memcpy(store_site + 1, &slot, sizeof(slot));
    hook_target = (void *)original;
    api.api_version = 2; api.struct_size = sizeof(api); api.hook = capture;
    api.symbol = symbol; api.log = record_log;
    CHECK(e1400_patch_apply(NULL, E1400_TARGET_GAME) != 0);
    CHECK(e1400_patch_apply(&api, E1400_TARGET_SERVER) != 0);
    api.api_version = 1;
    CHECK(e1400_patch_apply(&api, E1400_TARGET_GAME) != 0);
    api.api_version = 2; api.struct_size = 0;
    CHECK(e1400_patch_apply(&api, E1400_TARGET_GAME) != 0);
    api.struct_size = sizeof(api); api.hook = NULL;
    CHECK(e1400_patch_apply(&api, E1400_TARGET_GAME) != 0);
    api.hook = capture; api.symbol = NULL;
    CHECK(e1400_patch_apply(&api, E1400_TARGET_GAME) != 0);
    api.symbol = symbol;
    CHECK(hooks == 0);
    invoke(64, 128, 256, 32, 0xa5, 1, 32);
    CHECK(stored_side == 32);
    missing_symbol = 1;
    CHECK(e1400_patch_apply(&api, E1400_TARGET_GAME) == E1400_ERROR_SYMBOL);
    missing_symbol = 0;
    memset(store_site, 0, sizeof(store_site));
    CHECK(e1400_patch_apply(&api, E1400_TARGET_GAME) == E1400_ERROR_SYMBOL);
    memcpy(store_site + 1, &slot, sizeof(slot));
    hook_result = E1400_ERROR_CONFLICT;
    CHECK(e1400_patch_apply(&api, E1400_TARGET_GAME) == E1400_ERROR_CONFLICT);
    hook_result = 0;
    CHECK(MH_Initialize() == MH_OK);
    CHECK(e1400_patch_apply(&api, E1400_TARGET_GAME) == 0);
    CHECK(MH_EnableHook(hook_target) == MH_OK);
    invoke(64, 128, 256, 32, 0xa5, 1, 32);
    CHECK(stored_side == 128 && completion_logs == 1);
    stored_side = 7;
    invoke(64, 128, 256, 32, 0xa5, 1, 32);
    CHECK(stored_side == 128 && completion_logs == 2);
    /* Both room loading and scene switching consume this same stored side. */
    CHECK((size_t)stored_side * stored_side == 16384);
    CHECK(!e1400_ini_set(config, "patches", "shadowfix", "0"));
    CHECK(!e1400_manifest_enabled(&manifest, config));
    CHECK(MH_DisableHook(hook_target) == MH_OK);
    CHECK(MH_Uninitialize() == MH_OK);
    invoke(64, 128, 256, 32, 0xa5, 1, 32);
    CHECK(stored_side == 32);
    CHECK(DeleteFileA(config));
    return failures ? 1 : 0;
}
