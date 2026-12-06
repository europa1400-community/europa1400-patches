#include <string.h>

#include "e1400patch/patch_api.h"

enum {
    TOWN_WARNING_CAPACITY = 512,
    FORMAT_CAPACITY = 0x1800,
    SABOTAGE_OWNER_SLOTS = 768,
    PERSON_RECORD_SIZE = 0x21c,
    PERSON_HANDLE_OFFSET = 4,
};

static const char *const *localized_texts;
static const unsigned char *person_slots;

static void (__cdecl *format_game_text)(char *, uintptr_t, ...);
static int (__cdecl *show_game_box)(const char *, int);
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

static int has_text(const char *text)
{
    return text && text[strspn(text, " \t\r\n")] != '\0';
}

static int __cdecl format_town_warning(float homeless, float jobless, float danger, double justice,
                                       char *destination)
{
    char text[FORMAT_CAPACITY] = {0};
    unsigned id = town_warning(homeless, jobless, danger, justice);
    size_t length;

    destination[0] = '\0';
    if (!id || !has_text(localized_texts[id]) || !has_text(localized_texts[id + 1]))
        return 0;
    format_game_text(text, (uintptr_t)"%s%s", id, id + 1);
    length = strnlen(text, sizeof(text));
    if (length >= TOWN_WARNING_CAPACITY || !has_text(text))
        return 0;
    memcpy(destination, text, length + 1);
    return 1;
}

__declspec(naked) static void __cdecl select_town_warning(void)
{
    __asm {
        lea eax, [esp + 38h]
        push eax
        sub esp, 8
        fstp qword ptr [esp]
        // Each push advances ESP to the preceding score in the original frame.
        push dword ptr [esp + 28h]
        push dword ptr [esp + 28h]
        push dword ptr [esp + 28h]
        call format_town_warning
        add esp, 24
        mov edi, eax
        jmp dword ptr [town_report_continue]
    }
}

__declspec(naked) static void __cdecl begin_production_row(void)
{
    __asm {
        // This call adds a return address above the row's original frame.
        xor eax, eax
        mov dword ptr [esp + 20h], eax
        mov ebx, 26h
        ret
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

/* The caller still has the four formatter arguments on the stack when it
 * reaches the message box. Render and display the receipt at that call site. */
static void __cdecl show_sabotage_receipt(const char *unused_text, int flags, char *unused_buffer,
                                         unsigned text_id, unsigned owner, unsigned building_name)
{
    char text[FORMAT_CAPACITY] = {0};
    uint16_t slot;
    (void)unused_text;
    (void)unused_buffer;
    if (owner >= SABOTAGE_OWNER_SLOTS || text_id != 0x1701 || !has_text(localized_texts[text_id]))
        return;
    memcpy(&slot, person_slots + owner * PERSON_RECORD_SIZE, sizeof(slot));
    if (slot != owner)
        return;

    format_game_text(text, text_id, owner, building_name);
    if (strnlen(text, sizeof(text)) < sizeof(text) && has_text(text))
        show_game_box(text, flags);
}

static E1400Result install_edit(const E1400PatchApi *api, E1400Target target, const char *symbol,
                                uint32_t offset, const uint8_t *bytes, uint32_t length, uint32_t hash)
{
    E1400MemoryEdit edit = {0};

    edit.struct_size = sizeof(edit);
    edit.target = target;
    edit.symbol = symbol;
    edit.offset = offset;
    edit.length = length;
    edit.expected_hash = hash;
    edit.replacement = bytes;
    return api->edit_memory(api, &edit);
}

static E1400Result install_branch(const E1400PatchApi *api, E1400Target target, const char *symbol,
                                  uintptr_t destination, uint8_t opcode, uint32_t length, uint32_t hash)
{
    uint8_t bytes[8];
    uintptr_t site = (uintptr_t)api->symbol(target, symbol);
    uint32_t displacement;

    if (!site)
        return E1400_ERROR_SYMBOL;
    memset(bytes, 0x90, length);
    bytes[0] = opcode;
    displacement = (uint32_t)(destination - (site + 5));
    memcpy(bytes + 1, &displacement, sizeof(displacement));
    return install_edit(api, target, symbol, 0, bytes, length, hash);
}

E1400_PATCH_EXPORT int __cdecl e1400_patch_apply(const E1400PatchApi *api, E1400Target target)
{
    // German (0) and English (1) both expect the batch count before the product name.
    const uint8_t production_language[] = {0x83, 0xf8, 0x01, 0x76}; /* cmp eax, 1; jbe rel8 */
    const uint8_t owner_field = 0x27;
    const uint8_t skip_original_format[] = {0x90, 0x90, 0x90, 0x90, 0x90};
    const uint8_t *selected_operand, *text_operand, *person_operand;
    uintptr_t person_handles;
    E1400Result result;

    if (!api || target != E1400_TARGET_GAME || api->api_version < 2 ||
        api->struct_size < offsetof(E1400PatchApi, edit_memory) + sizeof(api->edit_memory) ||
        !api->symbol || !api->edit_memory)
        return E1400_ERROR_ARGUMENT;

    town_report_continue = api->symbol(target, "town_warning_continue");
    selected_operand = api->symbol(target, "production_selected_row_operand");
    text_operand = api->symbol(target, "uitext_localized_texts");
    person_operand = api->symbol(target, "uitext_person_slots");
    format_game_text = api->symbol(target, "format_text");
    show_game_box = api->symbol(target, "uitext_message_box");
    if (!town_report_continue || !selected_operand || !text_operand || !person_operand || !format_game_text || !show_game_box)
        return E1400_ERROR_SYMBOL;

    memcpy(&localized_texts, text_operand + 3, sizeof(localized_texts));
    memcpy(&person_handles, person_operand + 1, sizeof(person_handles));
    person_slots = (const unsigned char *)(person_handles - PERSON_HANDLE_OFFSET);
    memcpy(&production_selected_rows, selected_operand + 2, sizeof(production_selected_rows));

    result = install_branch(api, target, "town_warning_select", (uintptr_t)select_town_warning,
                            0xe9, 8, 0xe0e15b68u);
    if (result != E1400_OK)
        return result;
    result = install_branch(api, target, "production_row_init", (uintptr_t)begin_production_row,
                            0xe8, 7, 0xa9e88291u);
    if (result != E1400_OK)
        return result;
    result = install_branch(api, target, "production_missing_picked", (uintptr_t)record_picked_shortfall,
                            0xe8, 8, 0x7dfccb72u);
    if (result != E1400_OK)
        return result;
    result = install_branch(api, target, "sabotage_receipt_box", (uintptr_t)show_sabotage_receipt,
                            0xe8, 5, 0x2b911977u);
    if (result != E1400_OK)
        return result;

    result = install_edit(api, target, "production_language_single", 0, production_language,
                          sizeof(production_language), 0x8107dd3au);
    if (result != E1400_OK)
        return result;
    result = install_edit(api, target, "production_language_multiple", 0, production_language,
                          sizeof(production_language), 0x8107dd3au);
    if (result != E1400_OK)
        return result;
    result = install_edit(api, target, "sabotage_receipt_owner", 3, &owner_field, sizeof(owner_field), 0x200c87a0u);
    if (result != E1400_OK)
        return result;
    return install_edit(api, target, "sabotage_receipt_format", 0, skip_original_format,
                        sizeof(skip_original_format), 0x37aae9fdu);
}
