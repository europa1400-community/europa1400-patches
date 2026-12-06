#include <stdarg.h>

#define e1400_patch_apply rulerfavour_apply
#include "../patches/rulerfavour/rulerfavour.c"
#undef e1400_patch_apply

#define e1400_patch_apply optionsfix_apply
#include "../patches/optionsfix/optionsfix.c"
#undef e1400_patch_apply

#define e1400_patch_apply uitextfix_apply
#include "../patches/uitextfix/uitextfix.c"
#undef e1400_patch_apply

static uint8_t favour_cells[PERSON_SLOTS * PERSON_SLOTS];
static uint8_t companion_cells[PERSON_SLOTS * PERSON_SLOTS];
static unsigned draws;
static int selected = 2;
static int available = 5;
static int ingredient;

static int __cdecl next_draw(int modulus)
{
    return draws++ % (unsigned)modulus;
}

static int test_favour(void)
{
    const unsigned slot = 43;
    favour = favour_cells;
    companion = companion_cells;
    random_mod = next_draw;
    memset(favour, 5, sizeof(favour_cells));
    memset(companion, 3, sizeof(companion_cells));
    initialize_ruler_favour(slot);

    for (unsigned row = 0; row < PERSON_SLOTS; ++row) {
        for (unsigned col = 0; col < PERSON_SLOTS; ++col) {
            unsigned index = row * PERSON_SLOTS + col;
            unsigned initialized = row == slot || col == slot;
            uint8_t expected = initialized ? (uint8_t)(index % 64 - 32) : 5;
            if (favour[index] != expected || companion[index] != (initialized ? 0 : 3))
                return 0;
        }
    }
    return draws == PERSON_SLOTS * PERSON_SLOTS;
}

static int colour_percent(double scaled)
{
    int percent;
    __asm {
        fld qword ptr [scaled]
        call round_colour_percent
        mov percent, eax
    }
    return percent;
}

__declspec(naked) static int __cdecl production_shortfall(void)
{
    __asm {
        push ebp
        push esi
        push edi
        sub esp, 24h
        mov eax, dword ptr [ingredient]
        mov dword ptr [esp + 14h], eax
        mov dword ptr [esp + 1ch], 7
        xor edi, edi
        mov esi, offset available
        mov ebp, 15
        call record_picked_shortfall
        mov eax, ebp
        cmp eax, dword ptr [esp + 1ch]
        je shortfall_matches
        xor eax, eax
    shortfall_matches:
        add esp, 24h
        pop edi
        pop esi
        pop ebp
        ret
    }
}

static unsigned rendered_id, rendered_owner, box_calls;
static unsigned text_length = 2;
static int whitespace_only;
static const char *test_texts[0x1c0d];
static unsigned char test_people[SABOTAGE_OWNER_SLOTS * PERSON_RECORD_SIZE];
static unsigned test_owner;

static void __cdecl synthetic_format(char *destination, uintptr_t format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    rendered_id = format == 0x1701 ? (unsigned)format : va_arg(arguments, unsigned);
    rendered_owner = format == 0x1701 ? va_arg(arguments, unsigned) : 0;
    va_end(arguments);
    memset(destination, whitespace_only ? ' ' : 'a', text_length);
    destination[text_length] = '\0';
}

static int __cdecl synthetic_box(const char *text, int flags)
{
    if (!strcmp(text, "aa") && flags == 0)
        ++box_calls;
    return 0;
}

static float town_homeless = 0.25f, town_jobless = 0.27f, town_danger = 0.33f;
static double town_justice = 0.26;

__declspec(naked) static void __cdecl synthetic_town_continue(void)
{
    __asm {
        mov eax, edi
        add esp, 238h
        pop edi
        ret
    }
}

__declspec(naked) static int __cdecl town_frame(void)
{
    __asm {
        push edi
        sub esp, 238h
        mov eax, dword ptr [town_homeless]
        mov dword ptr [esp + 14h], eax
        mov eax, dword ptr [town_jobless]
        mov dword ptr [esp + 18h], eax
        mov eax, dword ptr [town_danger]
        mov dword ptr [esp + 1ch], eax
        fld qword ptr [town_justice]
        jmp select_town_warning
    }
}

__declspec(naked) static int __cdecl production_row_starts_clean(void)
{
    __asm {
        push ebx
        sub esp, 20h
        mov dword ptr [esp + 1ch], 42
        call begin_production_row
        or eax, dword ptr [esp + 1ch]
        xor ebx, 26h
        or eax, ebx
        add esp, 20h
        pop ebx
        ret
    }
}

__declspec(naked) static int __cdecl sabotage_frame(void)
{
    __asm {
        push edi
        mov edi, 123
        push edi
        sub esp, 12
        push 100
        push dword ptr [test_owner]
        push 1701h
        push 0
        push 0
        push 0
        call show_sabotage_receipt
        add esp, 24h
        pop eax
        xor eax, edi
        pop edi
        ret
    }
}

static int test_message_paths(void)
{
    char warning[TOWN_WARNING_CAPACITY];
    uint16_t slot = 21;

    localized_texts = test_texts;
    person_slots = test_people;
    test_texts[0x1c09] = "Warning heading";
    test_texts[0x1c0a] = "Warning subject";
    test_texts[0x1701] = "Receipt";
    memset(test_people, 0xff, sizeof(test_people));
    memcpy(test_people + 21 * PERSON_RECORD_SIZE, &slot, sizeof(slot));
    format_game_text = synthetic_format;
    show_game_box = synthetic_box;
    town_report_continue = synthetic_town_continue;

    if (town_frame() != 1 || rendered_id != 0x1c09)
        return 0;
    test_texts[0x1c0a] = "  \t";
    if (town_frame() != 0)
        return 0;
    test_texts[0x1c0a] = "Warning subject";

    test_owner = 21;
    if (sabotage_frame() != 0 || rendered_id != 0x1701 || rendered_owner != 21 || box_calls != 1)
        return 0;
    test_owner = 22;
    if (sabotage_frame() != 0 || rendered_owner != 21 || box_calls != 1)
        return 0;
    test_owner = 0xffff;
    if (sabotage_frame() != 0 || rendered_owner != 21 || box_calls != 1)
        return 0;

    test_owner = 21;
    whitespace_only = 1;
    if (town_frame() != 0 || sabotage_frame() != 0 || box_calls != 1)
        return 0;
    whitespace_only = 0;
    text_length = 0;
    if (town_frame() != 0 || sabotage_frame() != 0 || box_calls != 1)
        return 0;

    text_length = TOWN_WARNING_CAPACITY - 1;
    if (!format_town_warning(0.25f, 0.27f, 0.33f, 0.26, warning) ||
        strlen(warning) != TOWN_WARNING_CAPACITY - 1)
        return 0;
    text_length = TOWN_WARNING_CAPACITY;
    if (format_town_warning(0.25f, 0.27f, 0.33f, 0.26, warning) || warning[0])
        return 0;
    return production_row_starts_clean() == 0;
}

int main(void)
{
    if (!test_favour())
        return 1;
    if (colour_percent(32.99999) != 33 || colour_percent(-19.99999) != -20)
        return 2;
    if (town_warning(0.8f, 0.3f, 0.35f, 0.25) != 0x1bf9 ||
        town_warning(0.25f, 0.27f, 0.33f, 0.26) != 0x1c09 ||
        town_warning(0.24f, 0.23f, 0.22f, 0.25) != 0x1c01 ||
        town_warning(0.1f, 0.3f, 0.8f, 0.6) != 0)
        return 3;
    production_selected_rows = (uintptr_t)&selected;
    ingredient = 2;
    if (production_shortfall() != 10)
        return 4;
    ingredient = 3;
    if (production_shortfall() != 7)
        return 5;
    if (!test_message_paths())
        return 6;
    return 0;
}
