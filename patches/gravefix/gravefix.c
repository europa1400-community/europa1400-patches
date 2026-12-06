#include "e1400patch/patch_api.h"

E1400_PATCH_EXPORT int __cdecl e1400_patch_apply(const E1400PatchApi *api, E1400Target target)
{
    const uint8_t filter_by_type = 0;
    E1400MemoryEdit edit = {0};

    if (!api || target != E1400_TARGET_GAME || api->api_version < 2 ||
        api->struct_size < offsetof(E1400PatchApi, edit_memory) + sizeof(api->edit_memory) ||
        !api->edit_memory)
        return E1400_ERROR_ARGUMENT;

    /* The compost heap identifier is an object type. Look it up by type so
     * the original grave-selection routine can proceed when it is present. */
    edit.struct_size = sizeof(edit);
    edit.target = target;
    edit.symbol = "grave_compost_filter";
    edit.offset = 1;
    edit.length = sizeof(filter_by_type);
    edit.expected_hash = 0x010c56d3u;
    edit.replacement = &filter_by_type;
    return api->edit_memory(api, &edit);
}
