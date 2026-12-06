#include "../patches/equipfix/equipfix.c"

static EquipmentRow rows[3];
static uint8_t call_site[6];
static uint8_t rows_operand[5];
static int32_t removed_windows[3];
static size_t removed_count;
static void (__cdecl *remove_row)(uint32_t);

static void __cdecl fake_destroy_window(int32_t window)
{
    if (removed_count < sizeof(removed_windows) / sizeof(removed_windows[0]))
        removed_windows[removed_count++] = window;
}

static void *fake_symbol(const E1400PatchApi *api, E1400Target target, const char *name)
{
    (void)api;
    if (target != E1400_TARGET_GAME)
        return NULL;
    if (strcmp(name, "equipment_worker_remove") == 0)
        return call_site;
    if (strcmp(name, "equipment_rows_operand") == 0)
        return rows_operand;
    if (strcmp(name, "ui_window_destroy") == 0)
        return fake_destroy_window;
    return NULL;
}

static E1400Result __cdecl check_edit(const E1400PatchApi *api, const E1400MemoryEdit *edit)
{
    const uint8_t *bytes = edit->replacement;
    uint32_t displacement;

    (void)api;
    if (edit->target != E1400_TARGET_GAME || strcmp(edit->symbol, "equipment_worker_remove") != 0 ||
        edit->offset != 0 || edit->length != sizeof(call_site) || bytes[0] != 0x53 || bytes[1] != 0xe8)
        return E1400_ERROR_ARGUMENT;
    memcpy(&displacement, bytes + 2, sizeof(displacement));
    if ((uint32_t)((uintptr_t)call_site + sizeof(call_site)) + displacement !=
        (uint32_t)(uintptr_t)remove_worker_equipment)
        return E1400_ERROR_ARGUMENT;

    remove_row = (void (__cdecl *)(uint32_t))(uintptr_t)
        ((uint32_t)((uintptr_t)call_site + sizeof(call_site)) + displacement);
    return E1400_OK;
}

int main(void)
{
    E1400PatchApi api = {0};
    uint32_t background_address = (uint32_t)(uintptr_t)&rows[0].background;
    EquipmentRow occupied;

    for (size_t i = 0; i < 3; ++i) {
        rows[i].window = (int32_t)(30 + i);
        for (size_t slot = 0; slot < EQUIPMENT_SLOTS; ++slot) {
            rows[i].weapons[slot].control = (int32_t)(40 + i * EQUIPMENT_SLOTS + slot);
            rows[i].weapons[slot].item = (uint32_t)(slot + 1);
        }
    }
    rows[0].employee = 123;
    occupied = rows[0];

    memcpy(rows_operand + 1, &background_address, sizeof(background_address));
    api.api_version = E1400_PATCH_API_VERSION;
    api.struct_size = sizeof(api);
    api.patch_symbol = fake_symbol;
    api.edit_memory = check_edit;
    if (e1400_patch_apply(&api, E1400_TARGET_GAME) != E1400_OK)
        return 1;

    remove_row(sizeof(EquipmentRow));
    remove_row(2 * sizeof(EquipmentRow));
    if (removed_count != 2 || removed_windows[0] != 31 || removed_windows[1] != 32)
        return 2;
    if (memcmp(&rows[0], &occupied, sizeof(occupied)) != 0)
        return 3;
    for (size_t i = 1; i < 3; ++i) {
        for (size_t slot = 0; slot < EQUIPMENT_SLOTS; ++slot) {
            if (rows[i].weapons[slot].control != -1 || rows[i].weapons[slot].item != 0)
                return 4;
        }
    }
    return 0;
}
