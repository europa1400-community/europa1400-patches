#pragma once
#include <stdint.h>

enum MfFilter { MF_MASTER_DEATH, MF_MANAGED_INJURY, MF_MANAGED_DEATH, MF_PLAYER_WORKERS, MF_FILTER_COUNT };
#define MF_ORIGINAL_CATEGORY 0x60au
#define MF_TAG_BASE 0xe1400100u

static int mf_classify(uint32_t text, int identified, int master, int workplace, int managed)
{
    int death;
    if (!identified) return -1;
    switch (text) {
    case 0x1bae: case 0x1baf: case 0x4149: death = 0; break;
    case 0x1bb0: case 0x414a: case 0x1c51: case 0x4080: case 0x42f4: death = 1; break;
    default: return -1;
    }
    if (master) return death ? MF_MASTER_DEATH : -1;
    if (!workplace) return -1;
    if (!managed) return MF_PLAYER_WORKERS;
    return death ? MF_MANAGED_DEATH : MF_MANAGED_INJURY;
}

static int mf_tag_index(uint32_t category)
{
    return category >= MF_TAG_BASE && category < MF_TAG_BASE + MF_FILTER_COUNT
        ? (int)(category - MF_TAG_BASE) : -1;
}
