#include <string.h>

#include "e1400patch/patch_api.h"

static const void *(__cdecl *find_alchemist)(const void *building);
static int (__cdecl *has_formula_slot)(const void *alchemist);
static int (__cdecl *submit_invention)(const void *building, const void *record);
static int (__cdecl *show_message)(const char *text, int flags);
static const char *const *exhausted_message;

static int __cdecl invent_formula(const void *building, const void *record)
{
    const void *alchemist = find_alchemist(building);

    if (!alchemist)
        return 0;
    if (!has_formula_slot(alchemist)) {
        show_message(*exhausted_message, 0);
        return 0;
    }
    return submit_invention(building, record);
}

E1400_PATCH_EXPORT int __cdecl e1400_patch_apply(const E1400PatchApi *api, E1400Target target)
{
    /* The Improve jump skips the full invention check before it pushes any arguments. */
    uint8_t improve_jump[10] = {0xe9};
    uint8_t invent_call[5] = {0xe8};
    uintptr_t improve_site, improve_submit, invent_site;
    const uint8_t *message_load;
    uint32_t displacement;
    E1400MemoryEdit edit = {0};
    E1400Result result;

    if (!api || target != E1400_TARGET_GAME || api->api_version < 2 ||
        api->struct_size < offsetof(E1400PatchApi, edit_memory) + sizeof(api->edit_memory) ||
        !api->symbol || !api->edit_memory)
        return E1400_ERROR_ARGUMENT;

    improve_site = (uintptr_t)api->symbol(target, "alchemy_improve_gate");
    improve_submit = (uintptr_t)api->symbol(target, "alchemy_improve_submit");
    invent_site = (uintptr_t)api->symbol(target, "alchemy_invent_call");
    message_load = api->symbol(target, "alchemy_exhausted_message");
    find_alchemist = api->symbol(target, "alchemy_find_alchemist");
    has_formula_slot = api->symbol(target, "alchemy_has_formula_slot");
    submit_invention = api->symbol(target, "alchemy_invent_submit");
    show_message = api->symbol(target, "alchemy_show_message");
    if (!improve_site || !improve_submit || !invent_site || !message_load ||
        !find_alchemist || !has_formula_slot || !submit_invention || !show_message)
        return E1400_ERROR_SYMBOL;

    /* Read the relocated address of the game's localized text pointer. */
    memcpy(&exhausted_message, message_load + 2, sizeof(exhausted_message));

    displacement = (uint32_t)(improve_submit - (improve_site + 5));
    memcpy(improve_jump + 1, &displacement, sizeof(displacement));
    memset(improve_jump + 5, 0x90, sizeof(improve_jump) - 5);
    displacement = (uint32_t)((uintptr_t)invent_formula - (invent_site + sizeof(invent_call)));
    memcpy(invent_call + 1, &displacement, sizeof(displacement));

    edit.struct_size = sizeof(edit);
    edit.target = target;
    edit.symbol = "alchemy_improve_gate";
    edit.length = sizeof(improve_jump);
    edit.expected_hash = 0x85ea535fu;
    edit.replacement = improve_jump;
    result = api->edit_memory(api, &edit);
    if (result != E1400_OK)
        return result;

    edit.symbol = "alchemy_invent_call";
    edit.length = sizeof(invent_call);
    edit.expected_hash = 0xe29b720cu;
    edit.replacement = invent_call;
    return api->edit_memory(api, &edit);
}
