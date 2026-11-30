/* SDK example: edit a build-specific constant without embedding original game
 * bytes. Supply EDIT_EXPECTED_HASH from tools/edit_hash.py and a real manifest
 * and build table. This example is not itself a usable game fix. */
#include "e1400patch/patch_api.h"

#ifndef EDIT_EXPECTED_HASH
#error Define EDIT_EXPECTED_HASH using tools/edit_hash.py for the supported build
#endif

E1400_PATCH_EXPORT int __cdecl e1400_patch_apply(const E1400PatchApi *api, E1400Target target)
{
    E1400MemoryEdit edit = {0};
    uint32_t replacement = 10; /* Our chosen new value, not copied game bytes. */
    if (target != E1400_TARGET_GAME || api->api_version < 2 ||
        api->struct_size < offsetof(E1400PatchApi, edit_memory) + sizeof(api->edit_memory))
        return 1;
    edit.struct_size = sizeof(edit);
    edit.target = target;
    edit.symbol = "example_constant";
    edit.length = sizeof(replacement);
    edit.expected_hash = EDIT_EXPECTED_HASH;
    edit.replacement = &replacement;
    return api->edit_memory(api, &edit);
}
