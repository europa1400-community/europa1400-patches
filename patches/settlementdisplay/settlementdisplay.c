#include "e1400patch/patch_api.h"

E1400_PATCH_EXPORT int __cdecl e1400_patch_apply(const E1400PatchApi *api, E1400Target target)
{
    const uint8_t remove_display_surcharge[] = {0x90, 0x90};
    E1400MemoryEdit edit = {0};
    uintptr_t ransom_rate;
    E1400Result result;

    if (!api || target != E1400_TARGET_GAME || api->api_version < 2 ||
        api->struct_size < offsetof(E1400PatchApi, edit_memory) + sizeof(api->edit_memory) ||
        !api->symbol || !api->edit_memory)
        return E1400_ERROR_ARGUMENT;

    ransom_rate = (uintptr_t)api->symbol(target, "ransom_ninety_percent");
    if (!ransom_rate)
        return E1400_ERROR_SYMBOL;

    edit.struct_size = sizeof(edit);
    edit.target = target;
    edit.symbol = "ransom_display_share";
    edit.offset = 2; /* Address of the rate used by the highest displayed option. */
    edit.length = sizeof(ransom_rate);
    edit.expected_hash = 0xd373b4c4u;
    edit.replacement = &ransom_rate;
    result = api->edit_memory(api, &edit);
    if (result != E1400_OK)
        return result;

    edit.symbol = "divorce_display_adjustment";
    edit.offset = 0;
    edit.length = sizeof(remove_display_surcharge);
    edit.expected_hash = 0xf7dbe70eu;
    edit.replacement = remove_display_surcharge;
    return api->edit_memory(api, &edit);
}
