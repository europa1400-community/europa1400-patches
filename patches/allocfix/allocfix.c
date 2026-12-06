#include "e1400patch/patch_api.h"

E1400_PATCH_EXPORT int __cdecl e1400_patch_apply(const E1400PatchApi *api, E1400Target target)
{
    const uint32_t capacity = 262144;
    E1400MemoryEdit edit = {0};

    if (!api || target != E1400_TARGET_GAME || api->api_version < 2 ||
        api->struct_size < offsetof(E1400PatchApi, edit_memory) + sizeof(api->edit_memory) ||
        !api->edit_memory)
        return E1400_ERROR_ARGUMENT;

    edit.struct_size = sizeof(edit);
    edit.target = target;
    edit.symbol = "allocation_registry_capacity";
    edit.offset = 1; /* Capacity passed to the registry initializer. */
    edit.length = sizeof(capacity);
    edit.expected_hash = 0xfc9e478cu;
    edit.replacement = &capacity;
    return api->edit_memory(api, &edit);
}
