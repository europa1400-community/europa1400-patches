#include <string.h>

#include "e1400patch/patch_api.h"

static const void *town_warning_format;
static const void *town_report_continue;
static uintptr_t production_selected_rows;

static unsigned __cdecl town_warning(float homeless, float jobless, float danger, double justice)
{
    const double scores[] = {homeless, jobless, justice, danger};
    unsigned worst = 0;
    unsigned level;

    for (unsigned i = 0; i < sizeof(scores) / sizeof(scores[0]); ++i) {
        /* Keep the original warning gate, which considers all four scores. */
        if (!(scores[i] > 0.2))
            return 0;
        if (scores[i] > scores[worst])
            worst = i;
    }

    level = (scores[worst] >= 0.5) ? 2 : (scores[worst] >= 0.3 ? 1 : 0);
    return 0x1bf5u + 6u * worst + 2u * level;
}

__declspec(naked) static void __cdecl select_town_warning(void)
{
    __asm {
        sub esp, 8
        fstp qword ptr [esp]
        // The three averaged floats are in the original frame. The pushes
        // move ESP by the same amount as the gap between each pair of floats.
        push dword ptr [esp + 24h]
        push dword ptr [esp + 24h]
        push dword ptr [esp + 24h]
        call town_warning
        add esp, 20
        xor edi, edi
        mov ecx, eax
        test ecx, ecx
        jz continue_report
        jmp dword ptr [town_warning_format]
    continue_report:
        jmp dword ptr [town_report_continue]
    }
}

__declspec(naked) static void __cdecl record_picked_shortfall(void)
{
    __asm {
        mov eax, dword ptr [production_selected_rows]
        mov eax, dword ptr [edi + eax]
        cmp eax, dword ptr [esp + 18h]
        jne other_ingredient
        sub ebp, dword ptr [esi]
        mov dword ptr [esp + 20h], ebp
    other_ingredient:
        mov ebp, dword ptr [esp + 20h]
        ret
    }
}

E1400_PATCH_EXPORT int __cdecl e1400_patch_apply(const E1400PatchApi *api, E1400Target target)
{
    uint8_t town_jump[] = {0xe9, 0, 0, 0, 0, 0x90, 0x90, 0x90};
    uint8_t production_call[] = {0xe8, 0, 0, 0, 0, 0x90, 0x90, 0x90};
    const uint8_t owner_field = 0x27;
    const uint8_t *selected_operand;
    uintptr_t town_site, production_site;
    uint32_t displacement;
    E1400MemoryEdit edit = {0};
    E1400Result result;

    if (!api || target != E1400_TARGET_GAME || api->api_version < 2 ||
        api->struct_size < offsetof(E1400PatchApi, edit_memory) + sizeof(api->edit_memory) ||
        !api->symbol || !api->edit_memory)
        return E1400_ERROR_ARGUMENT;

    town_site = (uintptr_t)api->symbol(target, "town_warning_select");
    production_site = (uintptr_t)api->symbol(target, "production_missing_picked");
    selected_operand = api->symbol(target, "production_selected_row_operand");
    if (!town_site || !production_site || !selected_operand)
        return E1400_ERROR_SYMBOL;

    town_warning_format = (const void *)(town_site + 0xf2);
    town_report_continue = (const void *)(town_site + 0x10e);
    memcpy(&production_selected_rows, selected_operand + 2, sizeof(production_selected_rows));

    displacement = (uint32_t)((uintptr_t)select_town_warning - (town_site + 5));
    memcpy(town_jump + 1, &displacement, sizeof(displacement));
    displacement = (uint32_t)((uintptr_t)record_picked_shortfall - (production_site + 5));
    memcpy(production_call + 1, &displacement, sizeof(displacement));

    edit.struct_size = sizeof(edit);
    edit.target = target;
    edit.symbol = "town_warning_select";
    edit.length = sizeof(town_jump);
    edit.expected_hash = 0xe0e15b68u;
    edit.replacement = town_jump;
    result = api->edit_memory(api, &edit);
    if (result != E1400_OK)
        return result;

    edit.symbol = "production_missing_picked";
    edit.length = sizeof(production_call);
    edit.expected_hash = 0x7dfccb72u;
    edit.replacement = production_call;
    result = api->edit_memory(api, &edit);
    if (result != E1400_OK)
        return result;

    edit.symbol = "sabotage_receipt_owner";
    edit.offset = 3;
    edit.length = sizeof(owner_field);
    edit.expected_hash = 0x200c87a0u;
    edit.replacement = &owner_field;
    return api->edit_memory(api, &edit);
}
