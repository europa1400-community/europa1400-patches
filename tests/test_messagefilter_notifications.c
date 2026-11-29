/* Synthetic interfaces only. No game files or game implementation are required. */
#include <stdarg.h>
#include <stdlib.h>
#include "../patches/messagefilter/notifications.c"
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "failed at line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
static unsigned char building[64], master[0x21c], descriptor_seen[0xf8];
static uint32_t seen_category;
static uintptr_t format_args[3];
static int original_hidden, post_calls, edit_calls, hook_calls, fail_edit;
static E1400TargetInfo info;
static unsigned char *mock_master(const void *b) { CHECK(b == building); return master; }
static uintptr_t __cdecl mock_format(char *buffer, uint32_t text, ...)
{
    va_list args;
    va_start(args, text);
    format_args[0] = va_arg(args, uintptr_t);
    format_args[1] = va_arg(args, uintptr_t);
    format_args[2] = text == 0x4080 ? va_arg(args, uintptr_t) : 0;
    va_end(args);
    strcpy(buffer, "synthetic notification");
    return 123;
}
static uint32_t __cdecl mock_post6(uint32_t r, uint32_t t, const char *s, uint32_t f, uint32_t c, const char *i)
{
    CHECK(r == 11 && t == 12 && f == 13 && !strcmp(i, "icon") && !strcmp(s, "synthetic notification"));
    seen_category = c;
    ++post_calls;
    return 77;
}
static void __cdecl mock_post9(uint32_t r, uint32_t t, const char *s, uint32_t f, uint32_t c,
                             uint32_t j, uint32_t room, const char *i, const char *large)
{
    CHECK(j == 14 && room == 15 && !strcmp(large, "large"));
    mock_post6(r, t, s, f, c, i);
}
static int __cdecl mock_filtered(uint32_t c) { return c == MF_ORIGINAL_CATEGORY ? original_hidden : 17; }
static void *__cdecl mock_he_post(const unsigned char *d) { memcpy(descriptor_seen, d, sizeof(descriptor_seen)); return descriptor_seen; }
static const E1400TargetInfo *mock_target(E1400Target target) { CHECK(target == E1400_TARGET_GAME); return &info; }
static void *mock_symbol(E1400Target target, const char *name)
{
    size_t i;
    CHECK(target == E1400_TARGET_GAME);
    if (!strcmp(name, "format_text")) return (void *)mock_format;
    if (!strcmp(name, "building_find_master")) return (void *)mock_master;
    for (i = 0; i < sizeof(g_sites) / sizeof(g_sites[0]); ++i)
        if (!strcmp(name, g_sites[i].symbol)) return g_base + 0x1000 + i * 16;
    CHECK(0); return NULL;
}
static E1400Result __cdecl mock_edit(const E1400PatchApi *api, const E1400MemoryEdit *edit)
{
    uintptr_t destination;
    (void)api;
    CHECK(edit->length == 4 && edit->offset == 1 && edit->expected_hash == g_sites[edit_calls].hash);
    destination = (uintptr_t)mock_symbol(E1400_TARGET_GAME, edit->symbol) + 5 + *(const int32_t *)edit->replacement;
    CHECK(destination == (g_sites[edit_calls].three_args ? (uintptr_t)format3 : (uintptr_t)format2));
    ++edit_calls;
    return fail_edit ? E1400_ERROR_SIGNATURE : E1400_OK;
}
static int mock_hook(const E1400PatchApi *api, E1400Target target, const char *symbol, void *detour, void **original)
{
    (void)api; (void)target; CHECK(detour != NULL);
    if (!strcmp(symbol, "post_message_to_person")) *original = (void *)mock_post6;
    else if (!strcmp(symbol, "he_MessageBoxQuickjump")) *original = (void *)mock_post9;
    else if (!strcmp(symbol, "msg_is_filtered")) *original = (void *)mock_filtered;
    else if (!strcmp(symbol, "he_post")) *original = (void *)mock_he_post;
    else CHECK(0);
    ++hook_calls;
    return 0;
}
int main(void)
{
    const uint32_t texts[] = {0x1bae,0x1baf,0x4149,0x1bb0,0x414a,0x1c51,0x4080,0x42f4};
    unsigned char *person;
    unsigned char descriptor[0xf8], saved[0xf8];
    char buffer[64], other[64], temp[MAX_PATH], directory[MAX_PATH], ini[MAX_PATH];
    E1400PatchApi api = {0};
    size_t i;
    CHECK(GetTempPathA(sizeof(temp), temp));
    CHECK(GetTempFileNameA(temp, "emf", 0, directory));
    CHECK(DeleteFileA(directory) && CreateDirectoryA(directory, NULL));
    info.base = calloc(1, 0x460000);
    CHECK(info.base);
    api.patch_dir = directory;
    api.target = mock_target; api.symbol = mock_symbol; api.edit_memory = mock_edit; api.hook = mock_hook;
    CHECK(mf_notifications_install(&api, E1400_TARGET_GAME) == 0);
    CHECK(edit_calls == 10 && hook_calls == 4);
    person = person_slot(0);
    CHECK(person); person[2] = 1;
    *(void **)(person + 0x16c) = building;
    master[0x1b4] = 1;
    for (i = 0; i < sizeof(texts) / sizeof(texts[0]); ++i) {
        int death = i >= 3;
        CHECK(mf_classify(texts[i], 1, 0, 1, 1) == (death ? MF_MANAGED_DEATH : MF_MANAGED_INJURY));
        CHECK(mf_classify(texts[i], 1, 0, 1, 0) == MF_PLAYER_WORKERS);
        CHECK(mf_classify(texts[i], 1, 1, 1, 0) == (death ? MF_MASTER_DEATH : -1));
        CHECK(mf_classify(texts[i], 0, 0, 1, 1) == -1);
        CHECK(mf_classify(texts[i], 1, 0, 0, 0) == -1);
        if (texts[i] == 0x4080)
            CHECK(format3(buffer, texts[i], (uintptr_t)(person+0x30), (uintptr_t)(person+0x40), 75) == 123);
        else if (texts[i] == 0x1c51)
            CHECK(format2(buffer, texts[i], (uintptr_t)building, 0) == 123);
        else CHECK(format2(buffer, texts[i], 0, (uintptr_t)building) == 123);
        CHECK(post6(11,12,buffer,13,MF_ORIGINAL_CATEGORY,"icon") == 77);
        CHECK(seen_category == MF_TAG_BASE + (death ? MF_MANAGED_DEATH : MF_MANAGED_INJURY));
        CHECK(post6(11,12,buffer,13,MF_ORIGINAL_CATEGORY,"icon") == 77 && seen_category == MF_ORIGINAL_CATEGORY);
    }
    CHECK(format_args[0] == 0 && format_args[1] == (uintptr_t)building);
    person[0x164] = 1;
    format3(buffer,0x4080,(uintptr_t)(person+0x30),(uintptr_t)(person+0x40),75);
    CHECK(format_args[2] == 75);
    post9(11,12,buffer,13,MF_ORIGINAL_CATEGORY,14,15,"icon","large");
    CHECK(seen_category == MF_TAG_BASE + MF_MASTER_DEATH);
    person[0x164] = 0; master[0x1b4] = 0;
    format2(buffer,0x1bae,0,(uintptr_t)building);
    post9(11,12,buffer,13,MF_ORIGINAL_CATEGORY,14,15,"icon","large");
    CHECK(seen_category == MF_TAG_BASE + MF_PLAYER_WORKERS);
    strcpy(other, "synthetic notification");
    format2(buffer,0x1bae,0,(uintptr_t)building);
    post6(11,12,other,13,MF_ORIGINAL_CATEGORY,"icon");
    CHECK(seen_category == MF_ORIGINAL_CATEGORY); /* Equal text in another buffer is not captured context. */
    CHECK(identify(0x4080,(uintptr_t)(person+0x31),(uintptr_t)(person+0x40)) == -1);
    CHECK(identify(0x4080,(uintptr_t)(person+0x30),(uintptr_t)(person+0x41)) == -1);
    CHECK(identify(0x1bae,768,(uintptr_t)building) == -1);
    person[0x164] = 1;
    format2(buffer,0x1bae,0,(uintptr_t)building);
    post6(11,12,buffer,13,MF_ORIGINAL_CATEGORY,"icon");
    CHECK(seen_category == MF_ORIGINAL_CATEGORY); /* Master injuries retain the old filter. */
    person[2] = 0x14; master[0x1b4] = 1;
    format2(buffer,0x414a,0,(uintptr_t)building);
    post6(11,12,buffer,13,MF_ORIGINAL_CATEGORY,"icon");
    CHECK(seen_category == MF_TAG_BASE + MF_MANAGED_DEATH); /* A creature is not a master. */
    person[2] = 1; person[0x164] = 0;
    *(void **)(person+0x16c) = NULL;
    CHECK(identify(0x1bae,0,(uintptr_t)building) == -1); /* Stale workplace context is rejected. */
    *(void **)(person+0x16c) = building;
    format2(buffer,0x1bae,0,(uintptr_t)building);
    post6(11,12,buffer,13,0x605,"icon");
    CHECK(seen_category == 0x605);
    post6(11,12,buffer,13,MF_ORIGINAL_CATEGORY,"icon");
    CHECK(seen_category == MF_ORIGINAL_CATEGORY); /* Unrelated posts consume pending context too. */

    CHECK(mf_classify(0x9999,1,0,1,1) == -1);
    original_hidden = 1;
    for (i = 0; i < MF_FILTER_COUNT; ++i) {
        CHECK(filtered(MF_TAG_BASE + (uint32_t)i) == 1);
        CHECK(mf_notifications_set((int)i, 1));
        CHECK(filtered(MF_TAG_BASE + (uint32_t)i) == 0);
    }
    CHECK(filtered(MF_ORIGINAL_CATEGORY) == 1 && filtered(0x605) == 17);
    CHECK(mf_notifications_set(MF_MANAGED_INJURY, 0));
    g_loaded = 0; /* Reload the actual persisted file. */
    CHECK(filtered(MF_TAG_BASE + MF_MASTER_DEATH) == 0);
    CHECK(filtered(MF_TAG_BASE + MF_MANAGED_INJURY) == 1);
    for (i = 0; i < MF_FILTER_COUNT; ++i) {
        memset(descriptor, 0xa5, sizeof(descriptor)); descriptor[4] = 0x11;
        *(uint32_t *)(descriptor+0x58) = MF_TAG_BASE + (uint32_t)i;
        memcpy(saved,descriptor,sizeof(saved));
        CHECK(he_post(descriptor) == descriptor_seen);
        CHECK(!memcmp(saved,descriptor,sizeof(saved)));
        *(uint32_t *)(saved+0x58) = MF_ORIGINAL_CATEGORY;
        CHECK(!memcmp(saved,descriptor_seen,sizeof(saved)));
    }
    descriptor[4] = 0x72;
    he_post(descriptor); CHECK(!memcmp(descriptor,descriptor_seen,sizeof(descriptor)));
    descriptor[4] = 0x11; *(uint32_t *)(descriptor+0x58) = 0x605;
    he_post(descriptor); CHECK(!memcmp(descriptor,descriptor_seen,sizeof(descriptor)));
    fail_edit = 1; edit_calls = hook_calls = 0;
    CHECK(mf_notifications_install(&api,E1400_TARGET_GAME) != 0 && edit_calls == 1 && hook_calls == 0);
    _snprintf_s(ini,sizeof(ini),_TRUNCATE,"%s\\notifications.ini",directory);
    CHECK(DeleteFileA(ini) && RemoveDirectoryA(directory));
    free(info.base);
    CHECK(post_calls > 10);
    return 0;
}
