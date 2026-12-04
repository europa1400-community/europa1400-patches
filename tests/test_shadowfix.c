/* Exercise the actual module and hook without game files. */
#include <stdio.h>
#include <string.h>
#include "../patches/shadowfix/shadowfix.c"

static int failures, hooks, calls, hook_result;
static void (__cdecl *detour)(uint32_t, uint32_t, uint32_t, uint32_t, uint8_t, char, int32_t);
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

static void __cdecl original(uint32_t size, uint32_t maximum, uint32_t capacity,
                             uint32_t batch, uint8_t option, char alpha, int32_t side)
{
    ++calls;
    CHECK(size == 64 && maximum == 128 && capacity == 256 && batch == 32);
    CHECK(option == 0xa5 && alpha == 1 && side == 128);
}

static int capture(const E1400PatchApi *api, E1400Target target, const char *symbol,
                   void *replacement, void **trampoline)
{
    (void)api;
    ++hooks;
    CHECK(target == E1400_TARGET_GAME && strcmp(symbol, "shadow_init") == 0);
    detour = (ShadowInit)replacement;
    *trampoline = (void *)original;
    return hook_result;
}

int main(void)
{
    E1400PatchApi api = {0};
    api.api_version = 2; api.struct_size = sizeof(api); api.hook = capture;
    CHECK(e1400_patch_apply(NULL, E1400_TARGET_GAME) != 0);
    CHECK(e1400_patch_apply(&api, E1400_TARGET_SERVER) != 0);
    api.api_version = 1;
    CHECK(e1400_patch_apply(&api, E1400_TARGET_GAME) != 0);
    api.api_version = 2; api.struct_size = 0;
    CHECK(e1400_patch_apply(&api, E1400_TARGET_GAME) != 0);
    api.struct_size = sizeof(api); api.hook = NULL;
    CHECK(e1400_patch_apply(&api, E1400_TARGET_GAME) != 0);
    CHECK(hooks == 0);
    api.hook = capture;
    CHECK(e1400_patch_apply(&api, E1400_TARGET_GAME) == 0 && hooks == 1);
    detour(64, 128, 256, 32, 0xa5, 1, 32);
    CHECK(calls == 1);
    detour(64, 128, 256, 32, 0xa5, 1, 32);
    CHECK(calls == 2); /* Reinitialization receives the same resolution. */
    hook_result = E1400_ERROR_CONFLICT;
    CHECK(e1400_patch_apply(&api, E1400_TARGET_GAME) == E1400_ERROR_CONFLICT);
    return failures ? 1 : 0;
}
