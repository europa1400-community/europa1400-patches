#include <string.h>

#include "e1400patch/patch_api.h"

enum { EQUIPMENT_SLOTS = 6 };

typedef struct {
    int32_t control;
    uint32_t item;
} EquipmentSlot;

typedef struct {
    uint32_t employee;
    int32_t portrait;
    int32_t background;
    int32_t window;
    EquipmentSlot weapons[EQUIPMENT_SLOTS];
} EquipmentRow;

_Static_assert(offsetof(EquipmentRow, weapons) == 0x10, "equipment slot offset");
_Static_assert(sizeof(EquipmentRow) == 0x40, "equipment row stride");

static uint8_t *equipment_rows;
static void (__cdecl *destroy_window)(int32_t);

static void __cdecl remove_worker_equipment(uint32_t row_offset)
{
    EquipmentRow *row = (EquipmentRow *)(equipment_rows + row_offset);

    /* The window owns the weapon controls. Clear their cached IDs and item
     * keys as well so a new occupant starts with six empty slots. */
    destroy_window(row->window);
    for (size_t i = 0; i < EQUIPMENT_SLOTS; ++i) {
        row->weapons[i].control = -1;
        row->weapons[i].item = 0;
    }
}

E1400_PATCH_EXPORT int __cdecl e1400_patch_apply(const E1400PatchApi *api, E1400Target target)
{
    /* Pass EBX (the row's byte offset) in place of EAX (its child-window ID).
     * The original routine still clears the window ID after the call. */
    uint8_t call[6] = {0x53, 0xe8};
    E1400MemoryEdit edit = {0};
    const uint8_t *site, *rows_operand;
    uint32_t background_address, displacement;

    if (!api || target != E1400_TARGET_GAME || api->api_version < 3 ||
        api->struct_size < offsetof(E1400PatchApi, patch_symbol) + sizeof(api->patch_symbol) ||
        !api->patch_symbol || !api->edit_memory)
        return E1400_ERROR_ARGUMENT;

    site = api->patch_symbol(api, target, "equipment_worker_remove");
    rows_operand = api->patch_symbol(api, target, "equipment_rows_operand");
    destroy_window = api->patch_symbol(api, target, "ui_window_destroy");
    if (!site || !rows_operand || !destroy_window)
        return E1400_ERROR_SYMBOL;

    /* The verified initializer instruction embeds the address of row zero's
     * background field. Read the live operand so relocation is respected. */
    memcpy(&background_address, rows_operand + 1, sizeof(background_address));
    equipment_rows = (uint8_t *)((uintptr_t)background_address - offsetof(EquipmentRow, background));

    displacement = (uint32_t)((uintptr_t)remove_worker_equipment - ((uintptr_t)site + sizeof(call)));
    memcpy(call + 2, &displacement, sizeof(displacement));
    edit.struct_size = sizeof(edit);
    edit.target = target;
    edit.symbol = "equipment_worker_remove";
    edit.length = sizeof(call);
    edit.expected_hash = 0x86f88025u;
    edit.replacement = call;
    return api->edit_memory(api, &edit);
}
