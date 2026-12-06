#include "../patches/alchemyfix/alchemyfix.c"

static int building, record, alchemist;
static int known, capacity, inventions, warnings;
static const char warning[] = "Knowledge exhausted";
static const char *localized_text = warning;
static uint8_t message_load[2 + sizeof(void *)];
static uint8_t improve_site[32], invent_site[5];
static unsigned edits;

static const void *__cdecl fake_alchemist(const void *home)
{
    return home == &building ? &alchemist : NULL;
}

static int __cdecl fake_slot(const void *person)
{
    return person == &alchemist && known < capacity;
}

static int __cdecl fake_invent(const void *home, const void *data)
{
    if (home != &building || data != &record)
        return -1;
    ++inventions;
    return 1;
}

static int __cdecl fake_message(const char *text, int flags)
{
    if (text == warning && flags == 0)
        ++warnings;
    return 0;
}

static void *__cdecl symbol(E1400Target target, const char *name)
{
    if (target != E1400_TARGET_GAME)
        return NULL;
    if (!strcmp(name, "alchemy_improve_gate")) return improve_site;
    if (!strcmp(name, "alchemy_improve_submit")) return improve_site + 17;
    if (!strcmp(name, "alchemy_invent_call")) return invent_site;
    if (!strcmp(name, "alchemy_exhausted_message")) return message_load;
    if (!strcmp(name, "alchemy_find_alchemist")) return fake_alchemist;
    if (!strcmp(name, "alchemy_has_formula_slot")) return fake_slot;
    if (!strcmp(name, "alchemy_invent_submit")) return fake_invent;
    if (!strcmp(name, "alchemy_show_message")) return fake_message;
    return NULL;
}

static E1400Result __cdecl capture_edit(const E1400PatchApi *api, const E1400MemoryEdit *edit)
{
    const uint8_t *code = edit->replacement;
    uint32_t displacement;
    (void)api;

    if (edit->length < 5 || edit->target != E1400_TARGET_GAME || edit->offset != 0)
        return E1400_ERROR_ARGUMENT;
    memcpy(&displacement, code + 1, sizeof(displacement));
    if (edits == 0 && !strcmp(edit->symbol, "alchemy_improve_gate") &&
        edit->length == 10 && code[0] == 0xe9 && displacement == 17 - 5) {
        ++edits;
        return E1400_OK;
    }
    if (edits == 1 && !strcmp(edit->symbol, "alchemy_invent_call") &&
        edit->length == 5 && code[0] == 0xe8 &&
        displacement == (uint32_t)((uintptr_t)invent_formula - (uintptr_t)(invent_site + 5))) {
        ++edits;
        return E1400_OK;
    }
    return E1400_ERROR_ARGUMENT;
}

int main(void)
{
    const char *const *text_slot = &localized_text;
    E1400PatchApi api = {.api_version = 2, .struct_size = sizeof(api),
                        .symbol = symbol, .edit_memory = capture_edit};

    memcpy(message_load + 2, &text_slot, sizeof(text_slot));
    if (e1400_patch_apply(&api, E1400_TARGET_GAME) != E1400_OK || edits != 2)
        return 1;

    capacity = 6;
    known = 5;
    if (invent_formula(&building, &record) != 1 || inventions != 1 || warnings != 0)
        return 2;
    known = 6;
    if (invent_formula(&building, &record) != 0 || inventions != 1 || warnings != 1)
        return 3;
    capacity = known = 3;
    if (invent_formula(&building, &record) != 0 || inventions != 1 || warnings != 2)
        return 4;
    return 0;
}
