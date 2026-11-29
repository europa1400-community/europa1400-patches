/* Building-load fades are discarded by their creator. Ask the game's fade
 * lifecycle to release them on completion, preserving the fade-in flag.
 * Interface and behavior: README.md. No original instructions are embedded. */
#include "e1400patch/patch_api.h"

E1400_PATCH_EXPORT int __cdecl e1400_patch_apply(const E1400PatchApi *api, E1400Target target)
{
    E1400MemoryEdit edit = {0};
    const uint8_t flags = 2u | 8u; /* Fade in; release on completion. */
    if (!api || target != E1400_TARGET_GAME || api->api_version < 2 ||
        api->struct_size < offsetof(E1400PatchApi, edit_memory) + sizeof(api->edit_memory) ||
        !api->edit_memory)
        return E1400_ERROR_ARGUMENT;

    edit.struct_size = sizeof(edit);
    edit.target = target;
    edit.symbol = "fade_load_flags";
    edit.offset = 1; /* Flags operand, inside the verified patch-site window. */
    edit.length = sizeof(flags);
    edit.expected_hash = 0x070c6045u; /* tools/edit_hash.py; see README.md. */
    edit.replacement = &flags;
    return api->edit_memory(api, &edit);
}
