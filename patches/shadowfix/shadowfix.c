/* Original wrapper; interface and validation notes are in README.md. */
#include <windows.h>
#include <string.h>
#include "e1400patch/patch_api.h"

#define SHADOWFIX_ENV "E1400_BETTER_SHADOWS"
typedef void (__cdecl *ShadowInit)(uint32_t, uint32_t, uint32_t, uint32_t,
                                  uint8_t, char, int32_t);
static ShadowInit g_init;
static volatile LONG *g_grid_side;
static const E1400PatchApi *g_api;

static void __cdecl init_shadows(uint32_t texture_size, uint32_t texture_max,
                                uint32_t capacity, uint32_t batch_size,
                                uint8_t option, char alpha, int32_t grid_side)
{
    LONG before;
    /* Preserve initialization exactly, then update the engine's stored side
     * before any room receiver is created. Do this again on reinitialization. */
    g_init(texture_size, texture_max, capacity, batch_size, option, alpha, grid_side);
    before = InterlockedExchange(g_grid_side, 128);
    if (g_api->log)
        g_api->log(g_api, "shadow_init completed: room grid side %ld -> %ld (requested 128)",
                   before, *g_grid_side);
}

E1400_PATCH_EXPORT int __cdecl e1400_patch_apply(const E1400PatchApi *api, E1400Target target)
{
    char enabled[2] = {0};
    const unsigned char *site;
    if (!api || target != E1400_TARGET_GAME || api->api_version < 2 ||
        api->struct_size < E1400_PATCH_API_V1_SIZE || !api->hook || !api->symbol)
        return E1400_ERROR_ARGUMENT;
    if (GetEnvironmentVariableA(SHADOWFIX_ENV, enabled, sizeof(enabled)) != 1 || enabled[0] != '1') {
        if (api->log) api->log(api, "inactive: set " SHADOWFIX_ENV "=1 before launching to enable");
        return E1400_OK;
    }
    site = (const unsigned char *)api->symbol(target, "shadow_grid_store");
    if (!site) return E1400_ERROR_SYMBOL;
    /* Relocation-aware signature validation covers this absolute store's
     * operand. Obtain the data address from the verified running executable. */
    memcpy(&g_grid_side, site + 1, sizeof(g_grid_side));
    if (!g_grid_side) return E1400_ERROR_SYMBOL;
    g_api = api;
    if (api->log) api->log(api, "opt-in active; installing shadow_init hook (room grid side 128)");
    return api->hook(api, target, "shadow_init", (void *)init_shadows, (void **)&g_init);
}
