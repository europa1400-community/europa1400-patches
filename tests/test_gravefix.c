#include <string.h>

#include "e1400patch/patch_api.h"

int __cdecl e1400_patch_apply(const E1400PatchApi *api, E1400Target target);

static unsigned calls;
static E1400Result result;

static E1400Result __cdecl capture_edit(const E1400PatchApi *api, const E1400MemoryEdit *edit)
{
    (void)api;
    ++calls;
    if (edit->struct_size != sizeof(*edit) || edit->target != E1400_TARGET_GAME ||
        strcmp(edit->symbol, "grave_compost_filter") != 0 ||
        edit->offset != 1 || edit->length != 1 || edit->flags != 0 ||
        edit->expected_hash != 0x010c56d3u ||
        *(const uint8_t *)edit->replacement != 0)
        return E1400_ERROR_ARGUMENT;
    return result;
}

int main(void)
{
    E1400PatchApi api = {0};
    api.api_version = 2;
    api.struct_size = sizeof(api);
    api.edit_memory = capture_edit;

    if (e1400_patch_apply(&api, E1400_TARGET_SERVER) != E1400_ERROR_ARGUMENT || calls)
        return 1;
    if (e1400_patch_apply(&api, E1400_TARGET_GAME) != E1400_OK || calls != 1)
        return 2;
    result = E1400_ERROR_SIGNATURE;
    if (e1400_patch_apply(&api, E1400_TARGET_GAME) != result || calls != 2)
        return 3;
    return 0;
}
