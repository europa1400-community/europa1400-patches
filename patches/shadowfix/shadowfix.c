/* Keep the engine's shadow setup and lifecycle; refine only its height grid. */
#include "e1400patch/patch_api.h"

typedef void (__cdecl *ShadowInit)(uint32_t, uint32_t, uint32_t, uint32_t,
                                  uint8_t, char, int32_t);
static ShadowInit g_init;

static void __cdecl init_shadows(uint32_t texture_size, uint32_t texture_max,
                                uint32_t capacity, uint32_t batch_size,
                                uint8_t option, char alpha, int32_t grid_side)
{
    (void)grid_side;
    g_init(texture_size, texture_max, capacity, batch_size, option, alpha, 128);
}

E1400_PATCH_EXPORT int __cdecl e1400_patch_apply(const E1400PatchApi *api, E1400Target target)
{
    if (!api || target != E1400_TARGET_GAME || api->api_version < 2 ||
        api->struct_size < E1400_PATCH_API_V1_SIZE || !api->hook)
        return E1400_ERROR_ARGUMENT;
    return api->hook(api, target, "shadow_init", (void *)init_shadows, (void **)&g_init);
}
