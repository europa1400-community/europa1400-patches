/* harvestfix test without game files.
 *
 *   test_harvestfix <e1400patch.dll> <fixture_game.dll> <harvestfix.dll> <work dir>
 *
 * fixture_game stands in for the game executable (functions and globals with the game's symbol names, data symbols in
 * the build table with signature 0). The loader applies harvestfix to it as the game target. Then:
 * 1. the game's cancel check still runs; afterwards lease work kinds without issuer are cancelled (state -2), work with a
 *    living issuer, other kinds and actions already ending are untouched;
 * 2. the lease AI for a building whose owner slot is empty gives the lease back to the town once and does no work;
 *    buildings with a living owner reach the original;
 * 3. a ruler removed by the end-of-office routine first hands the buildings to the town; other kill requests do not.
 * Also: a lease repair that did not take effect is sent again after 200 AI runs; building id 0 works; nothing happens
 * while no town is set (before a game is loaded); the table has a comment line in [symbols].
 * A second run with repair_leases=0 and return_leases=0 checks that those parts are switched off. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "e1400core.h"

#define PERSON_SIZE 0x21c

static int g_failures, g_checks;

#define CHECK(condition)                                                                                                    \
    do {                                                                                                                    \
        g_checks++;                                                                                                         \
        if (!(condition)) {                                                                                                 \
            g_failures++;                                                                                                   \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);                                                     \
        }                                                                                                                   \
    } while (0)

static void write_file(const char *path, const char *text)
{
    FILE *file = fopen(path, "wb");
    if (file) {
        fputs(text, file);
        fclose(file);
    }
}

static const char *const FUNCTIONS[] = {"he_CancelInvalidBuildingAction", "ai_RunResourceMaster", "amt_RetireExpiredRulers",
                                        "cm_RequestKillSpieler",  "cm_SendSetGebBesitzer",    "gm_LookupEntityRecordById",
                                        "gm_TransferEntityBuildings"};
static const char *const GLOBALS[] = {"gm_CityEntity", "gm_EntitySlotTable"};

static int write_table(const char *file, const char *fixture_path, HMODULE fixture)
{
    char sha256[65], value[64];
    E1400Image image;
    if (e1400_sha256_file(fixture_path, sha256) || e1400_image_load(fixture_path, &image)) return -1;
    DeleteFileA(file);
    e1400_ini_set(file, "build", "id", "test-game");
    e1400_ini_set(file, "build", "target", "game");
    e1400_ini_set(file, "build", "file", "fixture_game.dll");
    e1400_ini_set(file, "build", "sha256", sha256);
    for (unsigned i = 0; i < sizeof(FUNCTIONS) / sizeof(FUNCTIONS[0]); i++) {
        uint32_t rva = (uint32_t)((uint8_t *)GetProcAddress(fixture, FUNCTIONS[i]) - (uint8_t *)fixture);
        snprintf(value, sizeof(value), "0x%08x,0x%08x", rva, e1400_image_signature(&image, rva));
        e1400_ini_set(file, "symbols", FUNCTIONS[i], value);
    }
    for (unsigned i = 0; i < sizeof(GLOBALS) / sizeof(GLOBALS[0]); i++) {
        uint32_t rva = (uint32_t)((uint8_t *)GetProcAddress(fixture, GLOBALS[i]) - (uint8_t *)fixture);
        snprintf(value, sizeof(value), "0x%08x,0x00000000", rva); /* data symbol */
        e1400_ini_set(file, "symbols", GLOBALS[i], value);
    }
    e1400_image_free(&image);
    {
        FILE *table = fopen(file, "ab"); /* a comment line like the ones tools/build_table.py writes into [symbols] */
        if (table) {
            fputs("; gm_CityEntity: data, from GOLDTL 0x00773da8 by 68 function(s) use it, 58 voted\r\n", table);
            fclose(table);
        }
    }
    return 0;
}

#define FX(type, name) (*(type *)GetProcAddress(fixture, name))
#define FXA(name) ((int *)GetProcAddress(fixture, name))

static void set_person(uint8_t *persons, int slot, int id)
{
    *(uint16_t *)(persons + slot * PERSON_SIZE) = (uint16_t)slot;
    *(int *)(persons + slot * PERSON_SIZE + 4) = id;
}

int main(int argc, char **argv)
{
    char root[E1400_PATH], dir[E1400_PATH], file[E1400_PATH], log[E1400_PATH], variable[E1400_PATH + 32];
    char fixture_path[E1400_PATH];
    HMODULE fixture, loader;
    E1400AttachFn attach;
    uint8_t *persons, action[0x14c], master[0x200], building[0x80];
    int settings_off = argc == 6 && !strcmp(argv[5], "--off");

    if (argc != 5 && !settings_off) {
        puts("usage: test_harvestfix <e1400patch.dll> <fixture_game.dll> <harvestfix.dll> <work dir> [--off]");
        return 2;
    }
    CreateDirectoryA(argv[4], NULL);
    snprintf(root, sizeof(root), "%s\\harvestfix-game%s", argv[4], settings_off ? "-off" : "");
    CreateDirectoryA(root, NULL);
    snprintf(dir, sizeof(dir), "%s\\e1400patch", root);
    CreateDirectoryA(dir, NULL);
    snprintf(dir, sizeof(dir), "%s\\e1400patch\\builds", root);
    CreateDirectoryA(dir, NULL);
    snprintf(log, sizeof(log), "%s\\e1400patch\\e1400patch.log", root);
    DeleteFileA(log);
    snprintf(dir, sizeof(dir), "%s\\patches", root);
    CreateDirectoryA(dir, NULL);
    snprintf(dir, sizeof(dir), "%s\\patches\\harvestfix", root);
    CreateDirectoryA(dir, NULL);
    snprintf(file, sizeof(file), "%s\\patch.ini", dir);
    write_file(file, "[patch]\nid=harvestfix\napi=1\nmodule=harvestfix.dll\ntargets=game\n[builds]\ngame=test-game\n"
                     "[symbols]\ngame=he_CancelInvalidBuildingAction,ai_RunResourceMaster,amt_RetireExpiredRulers,cm_RequestKillSpieler,"
                     "cm_SendSetGebBesitzer,gm_LookupEntityRecordById,gm_TransferEntityBuildings,gm_CityEntity,"
                     "gm_EntitySlotTable\n");
    snprintf(file, sizeof(file), "%s\\harvestfix.dll", dir);
    CHECK(CopyFileA(argv[3], file, FALSE));
    snprintf(file, sizeof(file), "%s\\e1400patch\\e1400patch.ini", root);
    write_file(file, settings_off ? "[harvestfix]\nrepair_leases=0\nreturn_leases=0\n" : "");

    snprintf(fixture_path, sizeof(fixture_path), "%s\\fixture_game.dll", root);
    CHECK(CopyFileA(argv[2], fixture_path, FALSE));
    fixture = LoadLibraryA(fixture_path);
    CHECK(fixture != NULL);
    if (!fixture) return 1;
    snprintf(file, sizeof(file), "%s\\e1400patch\\builds\\test-game.ini", root);
    CHECK(!write_table(file, fixture_path, fixture));

    /* people: the town (slot 0, id 1000), a living owner (slot 5, id 1005), the ruler (slot 7); slot 9 stays empty */
    persons = (uint8_t *)GetProcAddress(fixture, "gm_EntitySlotTable");
    set_person(persons, 0, 1000);
    set_person(persons, 5, 1005);
    set_person(persons, 7, FX(int, "fx_ruler_id"));
    FX(uint8_t *, "gm_CityEntity") = persons;

#define SETENV(name, val)                                                                                                   \
    snprintf(variable, sizeof(variable), "%s=%s", name, val);                                                               \
    _putenv(variable)
    snprintf(file, sizeof(file), "%s\\e1400patch\\e1400patch.ini", root);
    SETENV("E1400PATCH_CONFIG", file);
    snprintf(file, sizeof(file), "%s\\patches", root);
    SETENV("E1400PATCH_PATCHES_DIR", file);
    snprintf(file, sizeof(file), "%s\\mods", root);
    SETENV("E1400PATCH_MODS_DIR", file);
    snprintf(file, sizeof(file), "%s\\e1400patch\\builds", root);
    SETENV("E1400PATCH_BUILDS_DIR", file);
    SETENV("E1400PATCH_LOG", log);
    SETENV("E1400PATCH_GAME_DIR", root);

    loader = LoadLibraryA(argv[1]);
    attach = loader ? (E1400AttachFn)GetProcAddress(loader, E1400_ATTACH_EXPORT) : NULL;
    CHECK(attach && attach(E1400_TARGET_GAME, fixture, fixture_path) == 0);
    if (!attach) return 1;

    /* 1. cancel check: lease work without issuer is cancelled like work whose issuer died; nothing else changes */
    {
        void(__cdecl * cancel)(void *) = (void(__cdecl *)(void *))GetProcAddress(fixture, "he_CancelInvalidBuildingAction");
        static const unsigned char work[] = {0x03, 0x04, 0x08, 0x09, 0x14, 0x15, 0x28, 0x8c};
        for (unsigned i = 0; i < sizeof(work); i++) {
            memset(action, 0, sizeof(action));
            action[0] = work[i];
            *(uint16_t *)(action + 8) = 0xffff;
            *(int *)(action + 0x70) = 2;
            cancel(action);
            CHECK(*(int *)(action + 0x70) == -2 && FX(int, "fx_cancel_state_seen") == 2); /* set only after the game's check */
        }
        CHECK(FX(int, "fx_cancel_calls") == (int)sizeof(work)); /* the game's own check always runs first */
        action[0] = 0x28;
        *(uint16_t *)(action + 8) = 5; /* living issuer */
        *(int *)(action + 0x70) = 2;
        cancel(action);
        CHECK(*(int *)(action + 0x70) == 2);
        *(uint16_t *)(action + 8) = 9; /* issuer gone: the game itself cancels */
        cancel(action);
        CHECK(*(int *)(action + 0x70) == -2);
        action[0] = 0xa2; /* other kinds without issuer are left alone */
        *(uint16_t *)(action + 8) = 0xffff;
        *(int *)(action + 0x70) = 1;
        cancel(action);
        CHECK(*(int *)(action + 0x70) == 1);
        action[0] = 0x28; /* already ending: stays as it is */
        *(int *)(action + 0x70) = -1;
        cancel(action);
        CHECK(*(int *)(action + 0x70) == -1);
    }

    /* 2. lease AI */
    {
        int(__cdecl * run)(void *) = (int(__cdecl *)(void *))GetProcAddress(fixture, "ai_RunResourceMaster");
        memset(master, 0, sizeof(master));
        memset(building, 0, sizeof(building));
        *(uint8_t **)(master + 0x16c) = building;
        *(int *)(building + 1) = 242;
        *(uint16_t *)(building + 0x27) = 9; /* empty owner slot */
        int result = run(master);
        if (settings_off) {
            CHECK(FX(int, "fx_set_owner_calls") == 0 && FX(int, "fx_master_calls") == 1 && result == 1);
        } else {
            CHECK(FX(int, "fx_set_owner_calls") == 1 && FX(int, "fx_master_calls") == 0 && result == 0);
            CHECK(FXA("fx_set_owner_args")[0] == 242 && FXA("fx_set_owner_args")[1] == 1000 &&
                  FXA("fx_set_owner_args")[2] == 1000);
            for (int i = 0; i < 199; i++) run(master); /* the command has not taken effect yet: not repeated */
            CHECK(FX(int, "fx_set_owner_calls") == 1 && FX(int, "fx_master_calls") == 0);
            run(master); /* 200 runs later still not in effect (lost command, save loaded again): sent again */
            CHECK(FX(int, "fx_set_owner_calls") == 2 && FX(int, "fx_master_calls") == 0);
            *(uint16_t *)(building + 0x27) = 0; /* now owned by the town */
            run(master);
            CHECK(FX(int, "fx_set_owner_calls") == 2 && FX(int, "fx_master_calls") == 1);
            *(int *)(building + 1) = 0; /* building id 0 is repaired like any other */
            *(uint16_t *)(building + 0x27) = 9;
            run(master);
            CHECK(FX(int, "fx_set_owner_calls") == 3 && FXA("fx_set_owner_args")[0] == 0);
        }
        *(int *)(building + 1) = 242;
        *(uint16_t *)(building + 0x27) = 5; /* living owner */
        FX(int, "fx_master_calls") = 0;
        run(master);
        CHECK(FX(int, "fx_master_calls") == 1);
    }

    /* 3. end of a ruler's office */
    {
        void(__cdecl * retire)(void) = (void(__cdecl *)(void))GetProcAddress(fixture, "amt_RetireExpiredRulers");
        void(__cdecl * kill)(int, int) = (void(__cdecl *)(int, int))GetProcAddress(fixture, "cm_RequestKillSpieler");
        kill(1005, 1); /* an ordinary kill request: no transfer */
        CHECK(FX(int, "fx_transfer_calls") == 0 && FX(int, "fx_kill_calls") == 1);
        FX(int, "fx_kill_calls") = 0;
        retire();
        CHECK(FX(int, "fx_kill_calls") == 1 && FX(int, "fx_kill_id") == FX(int, "fx_ruler_id"));
        if (settings_off) {
            CHECK(FX(int, "fx_transfer_calls") == 0);
        } else {
            CHECK(FX(int, "fx_transfer_calls") == 1 && FX(int, "fx_transfer_before_kill"));
            CHECK(FX(void *, "fx_transfer_from") == persons + 7 * PERSON_SIZE && FX(void *, "fx_transfer_to") == persons);
            FX(int, "fx_transfer_kills") = 1; /* a transfer that itself requests a kill does not start a second transfer */
            retire();
            CHECK(FX(int, "fx_transfer_calls") == 2);
            FX(int, "fx_transfer_kills") = 0;
            FX(int, "fx_ruler_id") = 1000; /* the town is never handed to itself */
            retire();
            CHECK(FX(int, "fx_transfer_calls") == 2);
            FX(int, "fx_ruler_id") = 4711;
        }
    }

    /* 4. no town yet (no game loaded): parts 2 and 3 do nothing */
    {
        int(__cdecl * run)(void *) = (int(__cdecl *)(void *))GetProcAddress(fixture, "ai_RunResourceMaster");
        void(__cdecl * retire)(void) = (void(__cdecl *)(void))GetProcAddress(fixture, "amt_RetireExpiredRulers");
        int owner_calls = FX(int, "fx_set_owner_calls"), transfers = FX(int, "fx_transfer_calls");
        FX(uint8_t *, "gm_CityEntity") = NULL;
        *(uint16_t *)(building + 0x27) = 9;
        *(int *)(building + 1) = 243;
        FX(int, "fx_master_calls") = 0;
        run(master);
        CHECK(FX(int, "fx_master_calls") == 1 && FX(int, "fx_set_owner_calls") == owner_calls);
        retire();
        CHECK(FX(int, "fx_transfer_calls") == transfers);
    }

    printf("%d checks, %d failures: %s\n", g_checks, g_failures, g_failures ? "FAIL" : "PASS");
    return g_failures ? 1 : 0;
}
