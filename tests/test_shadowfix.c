/* Native hook regression: independent fixture code and synthetic symbol metadata. */
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "MinHook.h"
#include "e1400core.h"
#include "../patches/shadowfix/shadowfix.c"

static int failures, hooks, calls, hook_result, missing_symbol, completion_logs;
static int object_calls, fail_object_hook, fail_height_hook, coffin_logs;
static volatile LONG stored_side = 32;
static unsigned char store_site[16];
static void *hook_target, *object_hook_target, *height_hook_target;
static const void *bounds_stand, *bounds_mesh, *bounds_matrix;
static unsigned char bounds_points[8 * 0x50];
static int missing_bounds;
static void *last_height_node, *last_height_mesh, *last_height_projector;
static void *fixture_coffin, *fixture_stand;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

static __declspec(noinline) void __cdecl original(uint32_t size, uint32_t maximum, uint32_t capacity,
                                                uint32_t batch, uint8_t option, char alpha, int32_t side)
{
    ++calls;
    CHECK(size == 64 && maximum == 128 && capacity == 256 && batch == 32);
    CHECK(option == 0xa5 && alpha == 1 && side == 32);
    stored_side = side;
}

/* A fixture deliberately contaminates a height sample whenever it is called.
 * Suppressing just the identified decorations must retain the floor sample. */
static __declspec(noinline) int __cdecl original_add(void *node, void *grid)
{
    ++object_calls;
    if (node && grid) {
        unsigned char *heights = (unsigned char *)pointer_at(grid, 0x28);
        if (heights) heights[1] = 24;
    }
    return 17;
}

static void put_pointer(void *object, size_t offset, const void *value)
{
    memcpy((unsigned char *)object + offset, &value, sizeof(value));
}

static void put_integer(void *object, size_t offset, int32_t value)
{
    memcpy((unsigned char *)object + offset, &value, sizeof(value));
}

static void receiver_regression(void)
{
    unsigned char nodes[5][0x224] = {{0}}, before[sizeof(nodes)];
    unsigned char grid[0x34] = {0}, heights[4] = {4, 4, 4, 4};
    AddObject volatile invoke = original_add;
    int previous;
    const char *names[] = {"ub_SARG_DECKEL", "ub_TOTENSCHAEDEL", "ub_KNOCHEN", "ub_KNOCHEN", "ub_TISCH2_STEINMETZ"};
    put_integer(grid, 0x30, 1);
    put_integer(grid, 0x20, 2);
    put_pointer(grid, 0x28, heights);
    for (unsigned i = 0; i < 5; ++i) {
        strcpy((char *)nodes[i], names[i]);
        put_integer(nodes[i], 0x218, 4);
        nodes[i][0x215] = i == 0 ? 0x24 : 1; /* Coffin caster off; unrelated bits on. */
        nodes[i][0x216] = i == 0 ? 0x27 : (i == 4 ? 0xa3 : 0x20);
        if (i) put_pointer(nodes[i], 0x1fc, nodes[0]);
        if (i && i < 4) put_pointer(nodes[i], 0x1f4, nodes[i + 1]);
    }
    put_pointer(nodes[0], 0x200, nodes[1]);
    memcpy(before, nodes, sizeof(nodes));
    previous = object_calls;
    CHECK(invoke(nodes[0], grid) == 17 && object_calls == previous + 1);
    before[0x215] |= 1;
    CHECK(memcmp(before, nodes, sizeof(nodes)) == 0); /* Only the coffin caster bit changed. */
    CHECK(coffin_logs == 1);
    CHECK(invoke(nodes[0], grid) == 17 && coffin_logs == 1); /* Idempotent on refills. */
    heights[1] = 4;
    previous = object_calls;
    for (unsigned i = 1; i < 4; ++i) CHECK(invoke(nodes[i], grid) == 1);
    CHECK(object_calls == previous && heights[1] == 4);
    CHECK(memcmp(before, nodes, sizeof(nodes)) == 0); /* Geometry/caster flags untouched. */

    /* The caster change is just as narrow as the receiver assembly match. */
    nodes[0][0x215] = 0x24;
    put_integer(grid, 0x30, 2);
    CHECK(invoke(nodes[0], grid) == 17 && nodes[0][0x215] == 0x24);
    put_integer(grid, 0x30, 1); put_pointer(grid, 0x24, nodes);
    CHECK(invoke(nodes[0], grid) == 17 && nodes[0][0x215] == 0x24);
    put_pointer(grid, 0x24, NULL); put_pointer(grid, 0x28, NULL);
    CHECK(invoke(nodes[0], grid) == 17 && nodes[0][0x215] == 0x24);
    put_pointer(grid, 0x28, heights);
    strcpy((char *)nodes[0], "ub_SARG_DECKEL_other");
    CHECK(invoke(nodes[0], grid) == 17 && nodes[0][0x215] == 0x24);
    strcpy((char *)nodes[0], names[0]);
    put_pointer(nodes[3], 0x1f4, NULL);
    CHECK(invoke(nodes[0], grid) == 17 && nodes[0][0x215] == 0x24);
    put_pointer(nodes[3], 0x1f4, nodes[4]);
    nodes[0][0x216] = 0;
    CHECK(invoke(nodes[0], grid) == 17 && nodes[0][0x215] == 0x24);
    nodes[0][0x216] = 0x27;
    put_integer(nodes[0], 0x218, 2);
    CHECK(invoke(nodes[0], grid) == 17 && nodes[0][0x215] == 0x24);
    put_integer(nodes[0], 0x218, 4);
    CHECK(invoke(nodes[0], grid) == 17 && nodes[0][0x215] == 0x25);

    /* Every out-of-scope call still reaches the original callback and keeps its result. */
    CHECK(invoke(nodes[4], grid) == 17); /* Stand itself. */
    put_integer(grid, 0x30, 2);
    CHECK(invoke(nodes[1], grid) == 17); /* Walking grid. */
    put_integer(grid, 0x30, 1); put_pointer(grid, 0x24, nodes);
    CHECK(invoke(nodes[1], grid) == 17); /* Grid with navigation entries. */
    put_pointer(grid, 0x24, NULL); put_pointer(grid, 0x28, NULL);
    CHECK(invoke(nodes[1], grid) == 17);
    put_pointer(grid, 0x28, heights);
    CHECK(invoke(NULL, grid) == 17 && invoke(nodes[1], NULL) == 17);
    put_pointer(nodes[1], 0x1fc, NULL);
    CHECK(invoke(nodes[1], grid) == 17); /* Unparented skull. */
    put_pointer(nodes[1], 0x1fc, nodes[0]);
    strcpy((char *)nodes[0], "other_coffin");
    CHECK(invoke(nodes[1], grid) == 17);
    strcpy((char *)nodes[0], names[0]);
    strcpy((char *)nodes[1], "ub_TOTENSCHAEDEL_extra");
    CHECK(invoke(nodes[1], grid) == 17); /* Exact node name required. */
    strcpy((char *)nodes[1], names[1]);
    nodes[1][0x216] = 3;
    CHECK(invoke(nodes[1], grid) == 17); /* Already excluded decoration. */
    nodes[1][0x216] = 0x20; nodes[0][0x216] = 0;
    CHECK(invoke(nodes[1], grid) == 17); /* Parent participates in height sampling. */
    nodes[0][0x216] = 0x27;
    put_integer(nodes[1], 0x218, 3);
    CHECK(invoke(nodes[1], grid) == 17);
    put_integer(nodes[1], 0x218, 4);
    put_pointer(nodes[3], 0x1f4, NULL);
    CHECK(invoke(nodes[1], grid) == 17); /* Coffin without the chapel stand. */
    put_pointer(nodes[3], 0x1f4, nodes[4]);
    put_integer(nodes[4], 0x218, 2);
    CHECK(invoke(nodes[1], grid) == 17);
    put_integer(nodes[4], 0x218, 4);
    put_pointer(nodes[4], 0x1fc, NULL);
    CHECK(invoke(nodes[1], grid) == 17); /* Stand is not a child of this coffin. */
    put_pointer(nodes[4], 0x1fc, nodes[0]);
    put_pointer(nodes[1], 0x1f4, nodes[1]);
    CHECK(invoke(nodes[1], grid) == 17); /* Bounded scan of unexpected cycles. */
    put_pointer(nodes[1], 0x1f4, nodes[2]);
    heights[1] = 4;
    previous = object_calls;
    CHECK(invoke(nodes[1], grid) == 1 && object_calls == previous && heights[1] == 4);
}

static __declspec(noinline) const void *__cdecl fixture_bounds(const void *node, const void *mesh, const void *matrix)
{
    CHECK(node == bounds_stand && mesh == bounds_mesh && matrix == bounds_matrix);
    return missing_bounds ? NULL : bounds_points;
}

static __declspec(noinline) float __cdecl original_height(void *node, void *mesh, void *projector)
{
    last_height_node = node; last_height_mesh = mesh; last_height_projector = projector;
    if (node == fixture_coffin) return 30.0f;
    if (node == fixture_stand)
        return ((unsigned char *)fixture_coffin)[0x215] & 1 ? 30.0f : 9.5f;
    return 17.5f;
}

static void put_float(void *object, size_t offset, float value)
{
    memcpy((unsigned char *)object + offset, &value, sizeof(value));
}

static void projection_regression(void)
{
    unsigned char nodes[2][0x224] = {{0}}, before[sizeof(nodes)];
    unsigned char mesh[0x31c] = {0}, header[0x1f4] = {0}, instance[0x15f8] = {0};
    unsigned char projector = 0;
    ReceiverHeight volatile invoke = original_height;
    fixture_coffin = nodes[0]; fixture_stand = nodes[1];
    strcpy((char *)nodes[0], "ub_SARG_DECKEL");
    strcpy((char *)nodes[1], "ub_TISCH2_STEINMETZ");
    put_integer(nodes[0], 0x218, 4); put_integer(nodes[1], 0x218, 4);
    nodes[0][0x216] = 0x27; nodes[1][0x216] = 0xa3;
    nodes[0][0x215] = nodes[1][0x215] = 1;
    put_pointer(nodes[0], 0x200, nodes[1]);
    put_pointer(nodes[1], 0x1fc, nodes[0]);
    put_pointer(nodes[1], 0x1cc, mesh); put_pointer(nodes[1], 0x1ec, instance);
    put_pointer(mesh, 0x318, header);
    put_pointer(header, 0x1f0, (const void *)fixture_bounds);
    put_float(instance, 0x15f4, 2.5f);
    for (unsigned i = 0; i < 8; ++i) put_float(bounds_points, i * 0x50 + 4, 12.0f + i);
    put_float(bounds_points, 3 * 0x50 + 4, 7.0f);
    bounds_stand = nodes[1]; bounds_mesh = mesh; bounds_matrix = instance + 8;
    memcpy(before, nodes, sizeof(nodes));

    /* Reproduce the regression: an enabled parent raises the original child plane. */
    CHECK(g_receiver_height(nodes[1], mesh, &projector) == 30.0f);
    nodes[0][0x215] = 0;
    CHECK(g_receiver_height(nodes[1], mesh, &projector) == 9.5f);
    nodes[0][0x215] = 1;
    CHECK(invoke(nodes[0], mesh, &projector) == 9.5f);
    CHECK(invoke(nodes[1], mesh, &projector) == 9.5f);
    CHECK(memcmp(before, nodes, sizeof(nodes)) == 0); /* No temporary parent/flag mutations. */
    CHECK(invoke(nodes[1], mesh, &projector) == 9.5f); /* Independent of cached parent slots. */

    CHECK(invoke(NULL, mesh, &projector) == 17.5f);
    CHECK(last_height_node == NULL && last_height_mesh == mesh && last_height_projector == &projector);
    strcpy((char *)nodes[0], "other_coffin");
    CHECK(invoke(nodes[1], mesh, &projector) == 30.0f);
    strcpy((char *)nodes[0], "ub_SARG_DECKEL");
    missing_bounds = 1;
    CHECK(invoke(nodes[1], mesh, &projector) == 30.0f);
    missing_bounds = 0;
    put_pointer(nodes[1], 0x1cc, NULL);
    CHECK(invoke(nodes[1], mesh, &projector) == 30.0f);
    put_pointer(nodes[1], 0x1cc, mesh); put_pointer(nodes[1], 0x1ec, NULL);
    CHECK(invoke(nodes[1], mesh, &projector) == 30.0f);
    put_pointer(nodes[1], 0x1ec, instance); put_pointer(mesh, 0x318, NULL);
    CHECK(invoke(nodes[1], mesh, &projector) == 30.0f);
    put_pointer(mesh, 0x318, header); put_pointer(header, 0x1f0, NULL);
    CHECK(invoke(nodes[1], mesh, &projector) == 30.0f);
    put_pointer(header, 0x1f0, (const void *)fixture_bounds);
    put_float(bounds_points, 4, NAN);
    CHECK(invoke(nodes[0], mesh, &projector) == 30.0f);
    put_float(bounds_points, 4, 12.0f); put_float(instance, 0x15f4, INFINITY);
    CHECK(invoke(nodes[0], mesh, &projector) == 30.0f);
    put_float(instance, 0x15f4, 2.5f);
    nodes[1][0x215] |= 0x10;
    CHECK(invoke(nodes[1], mesh, &projector) == 30.0f); /* Alternate authored height mode. */
    nodes[1][0x215] &= ~0x10;
    CHECK(invoke(nodes[0], mesh, &projector) == 9.5f);
    CHECK(invoke(nodes[1], mesh, &projector) == 9.5f);
    CHECK(memcmp(before, nodes, sizeof(nodes)) == 0);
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
    if (strstr(text, "chapel coffin shadow casting enabled")) ++coffin_logs;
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
    CHECK(target == E1400_TARGET_GAME);
    if (hook_result) return hook_result;
    if (!strcmp(name, "shadow_init")) {
        CHECK(MH_CreateHook(hook_target, replacement, trampoline) == MH_OK);
    } else if (!strcmp(name, "nav_grid_add_object")) {
        if (fail_object_hook) return E1400_ERROR_CONFLICT;
        CHECK(MH_CreateHook(object_hook_target, replacement, trampoline) == MH_OK);
    } else {
        CHECK(!strcmp(name, "shadow_receiver_height"));
        if (fail_height_hook) return E1400_ERROR_CONFLICT;
        CHECK(MH_CreateHook(height_hook_target, replacement, trampoline) == MH_OK);
    }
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
    object_hook_target = (void *)original_add;
    height_hook_target = (void *)original_height;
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
    fail_object_hook = 1;
    CHECK(e1400_patch_apply(&api, E1400_TARGET_GAME) == E1400_ERROR_CONFLICT);
    CHECK(MH_RemoveHook(hook_target) == MH_OK); /* Loader discards the first reservation on failure. */
    fail_object_hook = 0;
    fail_height_hook = 1;
    CHECK(e1400_patch_apply(&api, E1400_TARGET_GAME) == E1400_ERROR_CONFLICT);
    CHECK(MH_RemoveHook(hook_target) == MH_OK);
    CHECK(MH_RemoveHook(object_hook_target) == MH_OK);
    fail_height_hook = 0;
    CHECK(e1400_patch_apply(&api, E1400_TARGET_GAME) == 0);
    CHECK(MH_EnableHook(MH_ALL_HOOKS) == MH_OK);
    invoke(64, 128, 256, 32, 0xa5, 1, 32);
    CHECK(stored_side == 128 && completion_logs == 1);
    stored_side = 7;
    invoke(64, 128, 256, 32, 0xa5, 1, 32);
    CHECK(stored_side == 128 && completion_logs == 2);
    receiver_regression();
    projection_regression();
    /* Both room loading and scene switching consume this same stored side. */
    CHECK((size_t)stored_side * stored_side == 16384);
    CHECK(!e1400_ini_set(config, "patches", "shadowfix", "0"));
    CHECK(!e1400_manifest_enabled(&manifest, config));
    CHECK(MH_DisableHook(MH_ALL_HOOKS) == MH_OK);
    CHECK(MH_Uninitialize() == MH_OK);
    invoke(64, 128, 256, 32, 0xa5, 1, 32);
    CHECK(stored_side == 32);
    CHECK(DeleteFileA(config));
    return failures ? 1 : 0;
}
