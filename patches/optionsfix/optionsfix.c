#include <string.h>

#include "e1400patch/patch_api.h"

static const struct {
    const char *symbol;
    uint32_t hash;
} colour_sites[] = {
    {"colour_ini_1", 0xdcee4366u}, {"colour_ini_2", 0x6a0d850cu},
    {"colour_ini_3", 0x4727520fu}, {"colour_ini_4", 0xb1706cf6u},
    {"colour_ini_5", 0xa1bc38e9u}, {"colour_ini_6", 0x27976768u},
    {"colour_ini_7", 0x50370fa6u}, {"colour_ini_8", 0xd6ae414fu},
    {"colour_ini_9", 0x36cec95cu}, {"colour_ini_10", 0x06dbabcdu},
    {"colour_ini_11", 0xbd1250aau}, {"colour_ini_12", 0xb138f2ccu},
    {"colour_gamma_1", 0xad7e7f60u}, {"colour_gamma_2", 0xe7c19db5u},
    {"colour_gamma_3", 0xae691c28u}, {"colour_gamma_4", 0x328c4472u},
    {"colour_gamma_5", 0xe6b13512u}, {"colour_gamma_6", 0x79f3bb9bu},
};

/* The input is already scaled to a percentage in ST(0). Round it to
 * nearest and restore the caller's x87 control word. */
__declspec(naked) static void __cdecl round_colour_percent(void)
{
    __asm {
        sub esp, 8
        fnstcw word ptr [esp]
        mov ax, word ptr [esp]
        and ax, 0f3ffh
        mov word ptr [esp + 2], ax
        fldcw word ptr [esp + 2]
        fistp dword ptr [esp + 4]
        fldcw word ptr [esp]
        mov eax, dword ptr [esp + 4]
        cdq
        add esp, 8
        ret
    }
}

E1400_PATCH_EXPORT int __cdecl e1400_patch_apply(const E1400PatchApi *api, E1400Target target)
{
    const uint8_t cancel_displacement = 0x4b; /* Apply committed volumes before closing. */
    uint8_t call[5] = {0xe8};
    E1400MemoryEdit edit = {0};
    E1400Result result;

    if (!api || target != E1400_TARGET_GAME || api->api_version < 2 ||
        api->struct_size < offsetof(E1400PatchApi, edit_memory) + sizeof(api->edit_memory) ||
        !api->symbol || !api->edit_memory)
        return E1400_ERROR_ARGUMENT;

    edit.struct_size = sizeof(edit);
    edit.target = target;
    edit.symbol = "sound_cancel_apply";
    edit.offset = 1;
    edit.length = sizeof(cancel_displacement);
    edit.expected_hash = 0xd50c118fu;
    edit.replacement = &cancel_displacement;
    result = api->edit_memory(api, &edit);
    if (result != E1400_OK)
        return result;

    edit.offset = 0;
    edit.length = sizeof(call);
    edit.replacement = call;
    for (size_t i = 0; i < sizeof(colour_sites) / sizeof(colour_sites[0]); ++i) {
        uintptr_t site = (uintptr_t)api->symbol(target, colour_sites[i].symbol);
        uint32_t displacement;

        if (!site)
            return E1400_ERROR_SYMBOL;
        displacement = (uint32_t)((uintptr_t)round_colour_percent - (site + sizeof(call)));
        memcpy(call + 1, &displacement, sizeof(displacement));
        edit.symbol = colour_sites[i].symbol;
        edit.expected_hash = colour_sites[i].hash;
        result = api->edit_memory(api, &edit);
        if (result != E1400_OK)
            return result;
    }
    return E1400_OK;
}
