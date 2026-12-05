#define e1400_patch_apply routefix_apply
#include "../patches/routefix/routefix.c"
#undef e1400_patch_apply

#define e1400_patch_apply allocfix_apply
#include "../patches/allocfix/allocfix.c"
#undef e1400_patch_apply

static int stops;
static int cleaned_up;
static int selected_route;
static int new_stop;

static void *__cdecl fake_append(void *route)
{
    if (route != &selected_route || stops == 8)
        return NULL;
    ++stops;
    return &new_stop;
}

/* Model the stack at the editor's two continuations. A return from either
 * one must reach the fixture caller with its original stack intact. */
__declspec(naked) static void *exercise_route_call(void)
{
    __asm {
        push offset selected_route
        call append_waypoint
        add esp, 4
        ret
    }
}

__declspec(naked) static void fake_cleanup(void)
{
    __asm {
        inc dword ptr [cleaned_up]
        ret
    }
}

static void *fake_symbol(E1400Target target, const char *name)
{
    if (target != E1400_TARGET_GAME)
        return NULL;
    if (strcmp(name, "route_add_call") == 0)
        return (void *)(uintptr_t)exercise_route_call;
    if (strcmp(name, "route_node_append") == 0)
        return (void *)(uintptr_t)fake_append;
    if (strcmp(name, "route_add_cleanup") == 0)
        return (void *)(uintptr_t)fake_cleanup;
    return NULL;
}

static E1400Result __cdecl check_route_edit(const E1400PatchApi *api, const E1400MemoryEdit *edit)
{
    const uint8_t *call = edit->replacement;
    uint32_t displacement;

    (void)api;
    if (strcmp(edit->symbol, "route_add_call") != 0 || edit->offset != 0 ||
        edit->length != 5 || call[0] != 0xe8)
        return E1400_ERROR_ARGUMENT;
    memcpy(&displacement, call + 1, sizeof(displacement));
    if ((uintptr_t)exercise_route_call + 5 + displacement != (uintptr_t)append_waypoint)
        return E1400_ERROR_ARGUMENT;
    return E1400_OK;
}

static E1400Result __cdecl check_allocation_edit(const E1400PatchApi *api, const E1400MemoryEdit *edit)
{
    uint32_t capacity;

    (void)api;
    if (strcmp(edit->symbol, "allocation_registry_capacity") != 0 || edit->offset != 1 ||
        edit->length != sizeof(capacity))
        return E1400_ERROR_ARGUMENT;
    memcpy(&capacity, edit->replacement, sizeof(capacity));
    return capacity == 262144 ? E1400_OK : E1400_ERROR_ARGUMENT;
}

int main(void)
{
    E1400PatchApi api = {0};

    api.api_version = E1400_PATCH_API_VERSION;
    api.struct_size = sizeof(api);
    api.symbol = fake_symbol;
    api.edit_memory = check_route_edit;
    if (routefix_apply(&api, E1400_TARGET_GAME) != E1400_OK)
        return 1;

    stops = 7;
    if (exercise_route_call() != &new_stop || stops != 8 || cleaned_up != 0)
        return 2;
    if (exercise_route_call() != NULL || stops != 8 || cleaned_up != 1)
        return 3;
    --stops;
    if (exercise_route_call() != &new_stop || stops != 8 || cleaned_up != 1)
        return 4;

    api.edit_memory = check_allocation_edit;
    if (allocfix_apply(&api, E1400_TARGET_GAME) != E1400_OK)
        return 5;
    return 0;
}
