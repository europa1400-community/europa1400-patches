#include "../patches/residencefix/residencefix.c"

static uint8_t prior[0x66];
static uint8_t incoming[0x66];
static uint8_t *current;

__declspec(naked) static int accepts_transfer(void)
{
    __asm {
        push ebx
        push esi
        mov ebx, offset incoming
        mov ecx, dword ptr [current]
        mov esi, 1
        call choose_transferred_home
        sete al
        movzx eax, al
        pop esi
        pop ebx
        ret
    }
}

int main(void)
{
    incoming[BUILDING_TYPE] = 7;
    prior[BUILDING_TYPE] = 4;
    prior[0x27] = 1;
    current = prior;
    if (accepts_transfer())
        return 1;

    current = NULL;
    if (!accepts_transfer())
        return 2;

    current = prior;
    prior[0x27] = 2;
    if (!accepts_transfer())
        return 3;
    prior[BUILDING_TYPE] = 8;
    if (accepts_transfer())
        return 4;

    prior[OCCUPANCY] = 12;
    if (prepare_home_move(prior, NULL, incoming) || prior[OCCUPANCY] != 12)
        return 5;
    prior[BUILDING_TYPE] = 4;
    if (!prepare_home_move(prior, NULL, incoming) || prior[OCCUPANCY] != 11)
        return 6;
    if (!prepare_home_move(prior, prior, incoming) || prior[OCCUPANCY] != 11)
        return 7;
    if (!prepare_home_move(prior, NULL, prior) || prior[OCCUPANCY] != 11)
        return 8;
    prior[OCCUPANCY] = 0;
    if (!prepare_home_move(prior, NULL, incoming) || prior[OCCUPANCY] != 0)
        return 9;
    if (!prepare_home_move(NULL, NULL, incoming))
        return 10;
    return 0;
}
