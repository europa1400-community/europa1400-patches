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
    return 0;
}
