#include <string.h>

#include "e1400patch/patch_api.h"

static void *route_append;
static void *route_cleanup;

/* The call site's success continuation expects the cdecl argument on the
 * stack. Its common cleanup path expects the stack from before the argument
 * was pushed. Transfer to cleanup directly when the route is full. */
__declspec(naked) static void __cdecl append_waypoint(void)
{
    __asm {
        push dword ptr [esp + 4]
        call dword ptr [route_append]
        add esp, 4
        test eax, eax
        jz full
        ret
    full:
        add esp, 8
        jmp dword ptr [route_cleanup]
    }
}

E1400_PATCH_EXPORT int __cdecl e1400_patch_apply(const E1400PatchApi *api, E1400Target target)
{
    uint8_t call[5] = {0xe8}; /* x86 near call with displacement from the next instruction. */
    E1400MemoryEdit edit = {0};
    uintptr_t site;
    uint32_t displacement;

    if (!api || target != E1400_TARGET_GAME || api->api_version < 2 ||
        api->struct_size < offsetof(E1400PatchApi, edit_memory) + sizeof(api->edit_memory) ||
        !api->symbol || !api->edit_memory)
        return E1400_ERROR_ARGUMENT;

    site = (uintptr_t)api->symbol(target, "route_add_call");
    route_append = api->symbol(target, "route_node_append");
    route_cleanup = api->symbol(target, "route_add_cleanup");
    if (!site || !route_append || !route_cleanup)
        return E1400_ERROR_SYMBOL;

    displacement = (uint32_t)((uintptr_t)append_waypoint - (site + sizeof(call)));
    memcpy(call + 1, &displacement, sizeof(displacement));

    edit.struct_size = sizeof(edit);
    edit.target = target;
    edit.symbol = "route_add_call";
    edit.length = sizeof(call);
    edit.expected_hash = 0x5e8c5637u;
    edit.replacement = call;
    return api->edit_memory(api, &edit);
}
