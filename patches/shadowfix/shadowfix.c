/* Original wrapper; interface and validation notes are in README.md. */
#include <windows.h>
#include <string.h>
#include "e1400patch/patch_api.h"

typedef void (__cdecl *ShadowInit)(uint32_t, uint32_t, uint32_t, uint32_t,
                                  uint8_t, char, int32_t);
typedef int (__cdecl *AddObject)(void *, void *);
static ShadowInit g_init;
static AddObject g_add_object;
static volatile LONG *g_grid_side;
static const E1400PatchApi *g_api;
static int g_filter_logged;
static int g_coffin_logged;

static void *pointer_at(const void *object, size_t offset)
{
    void *value;
    memcpy(&value, (const unsigned char *)object + offset, sizeof(value));
    return value;
}

static int32_t integer_at(const void *object, size_t offset)
{
    int32_t value;
    memcpy(&value, (const unsigned char *)object + offset, sizeof(value));
    return value;
}

static int named(const void *node, const char *name)
{
    return node && !_strnicmp((const char *)node, name, 64);
}

static int room_shadow_grid(const void *grid)
{
    return grid && integer_at(grid, 0x30) == 1 &&
        !pointer_at(grid, 0x24) && pointer_at(grid, 0x28);
}

static int chapel_coffin(const void *node)
{
    const void *child;
    if (!named(node, "ub_SARG_DECKEL") || integer_at(node, 0x218) != 4 ||
        (((const unsigned char *)node)[0x216] & 3) != 3) return 0;

    /* Identify the chapel's coffin-on-table assembly before the loader has
     * assigned the scene filename. Other coffins pass through. A bounded
     * sibling scan fails open on an unexpected hierarchy. */
    child = pointer_at(node, 0x200);
    for (unsigned i = 0; child && i < 32; ++i) {
        if (pointer_at(child, 0x1fc) != node) break;
        if (integer_at(child, 0x218) == 4 && named(child, "ub_TISCH2_STEINMETZ")) return 1;
        child = pointer_at(child, 0x1f4);
    }
    return 0;
}

static int chapel_receiver_decoration(const void *node, const void *grid)
{
    const unsigned char *bytes = (const unsigned char *)node;
    if (!node || !room_shadow_grid(grid) || integer_at(node, 0x218) != 4 || (bytes[0x216] & 3) ||
        (!named(node, "ub_TOTENSCHAEDEL") && !named(node, "ub_KNOCHEN"))) return 0;
    return chapel_coffin(pointer_at(node, 0x1fc));
}

static int __cdecl add_receiver_object(void *node, void *grid)
{
    if (room_shadow_grid(grid) && chapel_coffin(node)) {
        unsigned char *flags = (unsigned char *)node + 0x215;
        if (!(*flags & 1)) {
            /* The renderer checks this caster bit on every shadow preparation.
             * Set it before the first frame; preserve every other flag. */
            *flags |= 1;
            if (!g_coffin_logged && g_api->log) {
                g_api->log(g_api, "chapel coffin shadow casting enabled");
                g_coffin_logged = 1;
            }
        }
    }
    if (chapel_receiver_decoration(node, grid)) {
        if (!g_filter_logged && g_api->log) {
            g_api->log(g_api, "chapel receiver filter active: excluding coffin skull/bones from height sampling");
            g_filter_logged = 1;
        }
        /* Success continues the engine's scene traversal. The decorations' flags and
         * geometry stay untouched; their casting behavior is preserved. */
        return 1;
    }
    return g_add_object(node, grid);
}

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
    const unsigned char *site;
    int result;
    if (!api || target != E1400_TARGET_GAME || api->api_version < 2 ||
        api->struct_size < E1400_PATCH_API_V1_SIZE || !api->hook || !api->symbol)
        return E1400_ERROR_ARGUMENT;
    site = (const unsigned char *)api->symbol(target, "shadow_grid_store");
    if (!site) return E1400_ERROR_SYMBOL;
    /* Relocation-aware signature validation covers this absolute store's
     * operand. Obtain the data address from the verified running executable. */
    memcpy(&g_grid_side, site + 1, sizeof(g_grid_side));
    if (!g_grid_side) return E1400_ERROR_SYMBOL;
    g_api = api;
    if (api->log) api->log(api, "enabled by patch configuration; installing shadow_init hook (room grid side 128)");
    result = api->hook(api, target, "shadow_init", (void *)init_shadows, (void **)&g_init);
    if (result) return result;
    return api->hook(api, target, "nav_grid_add_object", (void *)add_receiver_object, (void **)&g_add_object);
}
