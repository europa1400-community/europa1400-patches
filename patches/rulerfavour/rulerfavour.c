#include <string.h>

#include "e1400patch/patch_api.h"

enum { PERSON_SLOTS = 768 };

static int (__cdecl *random_mod)(int);
static uint8_t *favour;
static uint8_t *companion;

static void __cdecl initialize_ruler_favour(unsigned slot)
{
    /* Preserve the original sequence and number of draws, including the
     * values that would have overwritten relationships between other people. */
    for (unsigned row = 0; row < PERSON_SLOTS; ++row) {
        for (unsigned col = 0; col < PERSON_SLOTS; ++col) {
            const int value = random_mod(64) - 32;
            if (row == slot || col == slot) {
                unsigned index = row * PERSON_SLOTS + col;
                favour[index] = (uint8_t)value;
                companion[index] = 0;
            }
        }
    }
}

__declspec(naked) static void __cdecl initialize_ruler_favour_at_site(void)
{
    __asm {
        movzx eax, word ptr [ebp]
        push eax
        call initialize_ruler_favour
        add esp, 4
        ret
    }
}

E1400_PATCH_EXPORT int __cdecl e1400_patch_apply(const E1400PatchApi *api, E1400Target target)
{
    uint8_t replacement[] = {0xe8, 0, 0, 0, 0, 0xeb, 0x2f};
    const uint8_t *stores;
    uintptr_t site;
    uint32_t displacement;
    E1400MemoryEdit edit = {0};

    if (!api || target != E1400_TARGET_GAME || api->api_version < 2 ||
        api->struct_size < offsetof(E1400PatchApi, edit_memory) + sizeof(api->edit_memory) ||
        !api->symbol || !api->edit_memory)
        return E1400_ERROR_ARGUMENT;

    site = (uintptr_t)api->symbol(target, "ruler_favour_init");
    stores = api->symbol(target, "ruler_favour_stores");
    random_mod = (int (__cdecl *)(int))(uintptr_t)api->symbol(target, "game_random_mod");
    if (!site || !stores || !random_mod)
        return E1400_ERROR_SYMBOL;

    /* Game matrix pointers come from the two verified store operands. */
    memcpy(&favour, stores + 3, sizeof(favour));
    memcpy(&companion, stores + 10, sizeof(companion));
    displacement = (uint32_t)((uintptr_t)initialize_ruler_favour_at_site - (site + 5));
    memcpy(replacement + 1, &displacement, sizeof(displacement));

    edit.struct_size = sizeof(edit);
    edit.target = target;
    edit.symbol = "ruler_favour_init";
    edit.length = sizeof(replacement);
    edit.expected_hash = 0x91818095u;
    edit.replacement = replacement;
    return api->edit_memory(api, &edit);
}
