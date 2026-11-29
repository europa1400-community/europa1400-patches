/* Own classification/transport logic, from the behaviour specification in README.md. */
#include <windows.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include "notifications.h"

static unsigned char *g_base;
static uintptr_t (__cdecl *g_format)(char *, uint32_t, ...);
static uint32_t (__cdecl *g_post6)(uint32_t, uint32_t, const char *, uint32_t, uint32_t, const char *);
static void (__cdecl *g_post9)(uint32_t, uint32_t, const char *, uint32_t, uint32_t, uint32_t, uint32_t, const char *, const char *);
static int (__cdecl *g_filtered)(uint32_t);
static void *(__cdecl *g_he_post)(const unsigned char *);
static unsigned char *(__cdecl *g_master)(const void *);
static char g_path[MAX_PATH];
static int g_shown[MF_FILTER_COUNT] = {-1, -1, -1, -1};
static int g_loaded;
static const char *g_keys[MF_FILTER_COUNT] = {
    "master_deaths", "managed_worker_injuries", "managed_worker_deaths", "player_run_worker_notices"
};
/* A formatter at a reviewed site supplies context for exactly its following post. */
static __declspec(thread) const char *g_pending_buffer;
static __declspec(thread) int g_pending_filter;

static void load_settings(void)
{
    int i;
    if (g_loaded) return;
    for (i = 0; i < MF_FILTER_COUNT; ++i) {
        int value = GetPrivateProfileIntA("notifications", g_keys[i], -1, g_path);
        g_shown[i] = value < 0 ? -1 : value != 0;
    }
    g_loaded = 1;
}

int mf_notifications_shown(int row)
{
    load_settings();
    if (row < 0 || row >= MF_FILTER_COUNT) return 1;
    return g_shown[row] < 0 ? !g_filtered(MF_ORIGINAL_CATEGORY) : g_shown[row];
}

int mf_notifications_set(int row, int shown)
{
    load_settings();
    if (row < 0 || row >= MF_FILTER_COUNT) return 0;
    g_shown[row] = shown != 0;
    return WritePrivateProfileStringA("notifications", g_keys[row], shown ? "1" : "0", g_path) != 0;
}

static unsigned char *person_slot(uintptr_t id)
{
    unsigned char *person;
    if (id >= 768) return NULL;
    person = g_base + (0x7f4ca0 - 0x400000) + id * 0x21c;
    return *(uint16_t *)person == id ? person : NULL;
}

static int identify(uint32_t text, uintptr_t a, uintptr_t b)
{
    unsigned char *person, *master;
    void *building;
    uintptr_t slot;
    if (text == 0x4080) {
        uintptr_t start = (uintptr_t)(g_base + (0x7f4ca0 - 0x400000));
        if (a < start + 0x30 || (a - start - 0x30) % 0x21c) return -1;
        slot = (a - start - 0x30) / 0x21c;
        person = person_slot(slot);
        if (!person || b != (uintptr_t)(person + 0x40)) return -1;
        building = *(void **)(person + 0x16c);
    } else {
        person = person_slot(text == 0x1c51 ? b : a);
        building = (void *)(text == 0x1c51 ? a : b);
        if (!person || *(void **)(person + 0x16c) != building) return -1;
    }
    if (!person || !person[2] || person[2] == 0x0f) return -1;
    master = building ? g_master(building) : NULL;
    return mf_classify(text, 1, person[0x164] != 0 &&
                       (person[2] == 1 || person[2] == 2 || person[2] == 6 || person[2] == 7), building != NULL,
                       master && (master[0x1b4] & 1));
}

static uintptr_t __cdecl format2(char *buffer, uint32_t text, uintptr_t a, uintptr_t b)
{
    int filter = identify(text, a, b);
    uintptr_t result = g_format(buffer, text, a, b);
    g_pending_buffer = buffer;
    g_pending_filter = filter;
    return result;
}

static uintptr_t __cdecl format3(char *buffer, uint32_t text, uintptr_t a, uintptr_t b, uintptr_t c)
{
    int filter = identify(text, a, b);
    uintptr_t result = g_format(buffer, text, a, b, c);
    g_pending_buffer = buffer;
    g_pending_filter = filter;
    return result;
}

static uint32_t category(const char *buffer, uint32_t original)
{
    int filter = g_pending_filter;
    int match = buffer == g_pending_buffer;
    g_pending_buffer = NULL;
    g_pending_filter = -1;
    return match && original == MF_ORIGINAL_CATEGORY && filter >= 0 && filter < MF_FILTER_COUNT
        ? MF_TAG_BASE + (uint32_t)filter : original;
}

static uint32_t __cdecl post6(uint32_t recipient, uint32_t target, const char *text,
                            uint32_t flags, uint32_t cat, const char *icon)
{
    return g_post6(recipient, target, text, flags, category(text, cat), icon);
}

static void __cdecl post9(uint32_t recipient, uint32_t target, const char *text,
                         uint32_t flags, uint32_t cat, uint32_t jump, uint32_t room,
                         const char *icon, const char *large_icon)
{
    g_post9(recipient, target, text, flags, category(text, cat), jump, room, icon, large_icon);
}

static int __cdecl filtered(uint32_t cat)
{
    int row = mf_tag_index(cat);
    return row >= 0 ? !mf_notifications_shown(row) : g_filtered(cat);
}

static void *__cdecl he_post(const unsigned char *descriptor)
{
    /* The descriptor is 0xF8 bytes; only message actions interpret +0x58 as category. */
    if (descriptor && descriptor[4] == 0x11 && mf_tag_index(*(const uint32_t *)(descriptor + 0x58)) >= 0) {
        unsigned char copy[0xf8];
        memcpy(copy, descriptor, sizeof(copy));
        *(uint32_t *)(copy + 0x58) = MF_ORIGINAL_CATEGORY;
        return g_he_post(copy);
    }
    return g_he_post(descriptor);
}

#include "notification_sites.h"

int mf_notifications_install(const E1400PatchApi *api, E1400Target target)
{
    size_t i;
    g_base = api->target(target)->base;
    if (_snprintf_s(g_path, sizeof(g_path), _TRUNCATE, "%s\\notifications.ini", api->patch_dir) < 0) return 1;
#define RESOLVE(slot, name) do { *(void **)(&(slot)) = api->symbol(target, name); if (!(slot)) return 1; } while (0)
    RESOLVE(g_format, "format_text");
    RESOLVE(g_master, "building_find_master");
#undef RESOLVE
    for (i = 0; i < sizeof(g_sites) / sizeof(g_sites[0]); ++i) {
        E1400MemoryEdit edit = {0};
        unsigned char *site = api->symbol(target, g_sites[i].symbol);
        uint32_t relative;
        if (!site) return 1;
        relative = (uint32_t)((g_sites[i].three_args ? (uintptr_t)format3 : (uintptr_t)format2) - ((uintptr_t)site + 5));
        edit.struct_size = sizeof(edit);
        edit.target = target;
        edit.symbol = g_sites[i].symbol;
        edit.offset = 1;
        edit.length = sizeof(relative);
        edit.expected_hash = g_sites[i].hash;
        edit.replacement = &relative;
        if (api->edit_memory(api, &edit)) return 1;
    }
    if (api->hook(api, target, "post_message_to_person", (void *)post6, (void **)&g_post6) ||
        api->hook(api, target, "he_MessageBoxQuickjump", (void *)post9, (void **)&g_post9) ||
        api->hook(api, target, "msg_is_filtered", (void *)filtered, (void **)&g_filtered) ||
        api->hook(api, target, "he_post", (void *)he_post, (void **)&g_he_post)) return 1;
    return 0;
}
