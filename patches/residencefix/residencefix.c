#include <string.h>

#include "e1400patch/patch_api.h"

enum { BUILDING_TYPE = 0, OCCUPANCY = 0x65 };

static int __cdecl prepare_home_move(uint8_t *old_home, const uint8_t *site, const uint8_t *new_home)
{
    if (!old_home || old_home == site || old_home == new_home)
        return 1;

    if (old_home[BUILDING_TYPE] > new_home[BUILDING_TYPE])
        return 0;

    if (old_home[OCCUPANCY])
        --old_home[OCCUPANCY];
    return 1;
}

/* Return the decision in EAX and preserve the finished building in ECX
 * for the game's residence assignment and housing update. */
__declspec(naked) static void __cdecl finish_home_move(void)
{
    __asm {
        push ecx
        push ecx
        push ebp
        push eax
        call prepare_home_move
        add esp, 12
        pop ecx
        test eax, eax
        ret
    }
}

/* ZF is set when the incoming building can become the residence.
 * The original assignment still needs its index in EAX and building in EBX. */
__declspec(naked) static void __cdecl choose_transferred_home(void)
{
    __asm {
        test ecx, ecx
        jz done
        cmp word ptr [ecx + 27h], si
        je keep_home
        mov dl, byte ptr [ebx]
        cmp byte ptr [ecx], dl
        seta dl
        test dl, dl
    done:
        ret
    keep_home:
        mov edx, 1
        test edx, edx
        ret
    }
}

E1400_PATCH_EXPORT int __cdecl e1400_patch_apply(const E1400PatchApi *api, E1400Target target)
{
    const uint8_t skip_owner_clear = 0x6e;
    uint8_t keep_owned_home[] = {
        0xe8, 0, 0, 0, 0,       /* Call choose_transferred_home. */
        0x75, 0x0a,             /* Skip assignment when keeping the old home. */
        0x90, 0x90, 0x90
    };
    uint8_t choose_finished_home[] = {
        0xe8, 0, 0, 0, 0,       /* Call finish_home_move. */
        0x74, 0x08,             /* Skip assignment when the result is zero. */
        0x90
    };
    E1400MemoryEdit edit = {0};
    E1400Result result;
    uintptr_t transfer_site, finish_site;
    uint32_t displacement;

    if (!api || target != E1400_TARGET_GAME || api->api_version < 2 ||
        api->struct_size < offsetof(E1400PatchApi, edit_memory) + sizeof(api->edit_memory) ||
        !api->symbol || !api->edit_memory)
        return E1400_ERROR_ARGUMENT;

    transfer_site = (uintptr_t)api->symbol(target, "residence_choose_home");
    finish_site = (uintptr_t)api->symbol(target, "residence_finish_choice");
    if (!transfer_site || !finish_site)
        return E1400_ERROR_SYMBOL;
    displacement = (uint32_t)((uintptr_t)choose_transferred_home - (transfer_site + 5));
    memcpy(keep_owned_home + 1, &displacement, sizeof(displacement));
    displacement = (uint32_t)((uintptr_t)finish_home_move - (finish_site + 5));
    memcpy(choose_finished_home + 1, &displacement, sizeof(displacement));

    edit.struct_size = sizeof(edit);
    edit.target = target;
    edit.symbol = "residence_same_owner";
    edit.offset = 1;
    edit.length = sizeof(skip_owner_clear);
    edit.expected_hash = 0xc70bfb85u;
    edit.replacement = &skip_owner_clear;
    result = api->edit_memory(api, &edit);
    if (result != E1400_OK)
        return result;

    edit.symbol = "residence_choose_home";
    edit.offset = 0;
    edit.length = sizeof(keep_owned_home);
    edit.expected_hash = 0x1755d3bdu;
    edit.replacement = &keep_owned_home;
    result = api->edit_memory(api, &edit);
    if (result != E1400_OK)
        return result;

    edit.symbol = "residence_finish_choice";
    edit.length = sizeof(choose_finished_home);
    edit.expected_hash = 0x2330a16bu;
    edit.replacement = choose_finished_home;
    return api->edit_memory(api, &edit);
}
