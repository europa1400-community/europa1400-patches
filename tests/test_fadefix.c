/* Test the actual module entry point without game files or a live executable. */
#include "e1400patch/patch_api.h"
#include <stdio.h>
#include <string.h>

int __cdecl e1400_patch_apply(const E1400PatchApi *api, E1400Target target);
static unsigned calls;
static int failures;
static E1400Result result;

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "line %d: %s\n", __LINE__, #condition); ++failures; \
} } while (0)

static E1400Result __cdecl capture(const E1400PatchApi *api, const E1400MemoryEdit *edit)
{
    (void)api;
    ++calls;
    CHECK(edit->struct_size == sizeof(*edit));
    CHECK(edit->target == E1400_TARGET_GAME);
    CHECK(strcmp(edit->symbol, "fade_load_flags") == 0);
    CHECK(edit->offset == 1 && edit->length == 1);
    CHECK(edit->flags == 0);
    CHECK(edit->expected_hash == 0x070c6045u);
    CHECK(*(const uint8_t *)edit->replacement == 10);
    return result;
}

int main(void)
{
    E1400PatchApi api = {0};
    api.api_version = 2;
    api.struct_size = sizeof(api);
    api.edit_memory = capture;
    CHECK(e1400_patch_apply(NULL, E1400_TARGET_GAME) != 0);
    CHECK(e1400_patch_apply(&api, E1400_TARGET_SERVER) != 0);
    api.api_version = 1;
    CHECK(e1400_patch_apply(&api, E1400_TARGET_GAME) != 0);
    api.api_version = 2;
    api.struct_size = E1400_PATCH_API_V1_SIZE;
    CHECK(e1400_patch_apply(&api, E1400_TARGET_GAME) != 0);
    api.struct_size = sizeof(api);
    api.edit_memory = NULL;
    CHECK(e1400_patch_apply(&api, E1400_TARGET_GAME) != 0);
    CHECK(calls == 0);
    api.edit_memory = capture;
    CHECK(e1400_patch_apply(&api, E1400_TARGET_GAME) == E1400_OK);
    CHECK(calls == 1);
    result = E1400_ERROR_SIGNATURE;
    CHECK(e1400_patch_apply(&api, E1400_TARGET_GAME) == E1400_ERROR_SIGNATURE);
    CHECK(calls == 2);
    return failures ? 1 : 0;
}
