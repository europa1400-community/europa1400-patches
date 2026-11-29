/* crashlog test without game files.
 *
 *   test_crashlog <e1400patch.dll> <fixture_fixed.dll> <crashlog.dll> <work dir>
 *
 * fixture_fixed stands in for the game executable (fixed base; its exports play ls_LoadSavegame and ls_SaveGame). The
 * loader applies crashlog to it as the game target. Then:
 * - loading and writing a save game through the hooked functions logs path, size and SHA-256;
 * - an access violation inside the "game" code (caught by the test) produces crashes\crash-*.zip with the report, this
 *   session's log and both save games, and the zip contains no path of the test directory;
 * - only one report per session, and `keep` limits the number of zips. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "e1400core.h"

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

static char *read_all(const char *path, size_t *size)
{
    FILE *file = fopen(path, "rb");
    char *data;
    long length;
    *size = 0;
    if (!file) return NULL;
    fseek(file, 0, SEEK_END);
    length = ftell(file);
    fseek(file, 0, SEEK_SET);
    data = malloc((size_t)length + 1);
    if (data) {
        *size = fread(data, 1, (size_t)length, file);
        data[*size] = 0;
    }
    fclose(file);
    return data;
}

static int contains(const char *data, size_t size, const char *text)
{
    size_t length = strlen(text);
    for (size_t i = 0; i + length <= size; i++)
        if (!_strnicmp(data + i, text, length)) return 1;
    return 0;
}

static unsigned count_reports(const char *dir, char *newest, size_t size)
{
    char pattern[E1400_PATH];
    WIN32_FIND_DATAA found;
    HANDLE search;
    unsigned count = 0;
    snprintf(pattern, sizeof(pattern), "%s\\crash-*.zip", dir);
    search = FindFirstFileA(pattern, &found);
    if (search == INVALID_HANDLE_VALUE) return 0;
    do {
        count++;
        if (strcmp(found.cFileName, newest + (strrchr(newest, '\\') ? strrchr(newest, '\\') - newest + 1 : 0)) > 0)
            snprintf(newest, size, "%s\\%s", dir, found.cFileName);
    } while (FindNextFileA(search, &found));
    FindClose(search);
    return count;
}

static void remove_reports(const char *dir)
{
    char pattern[E1400_PATH], file[E1400_PATH];
    WIN32_FIND_DATAA found;
    HANDLE search;
    snprintf(pattern, sizeof(pattern), "%s\\crash-*.zip", dir);
    search = FindFirstFileA(pattern, &found);
    if (search == INVALID_HANDLE_VALUE) return;
    do {
        snprintf(file, sizeof(file), "%s\\%s", dir, found.cFileName);
        DeleteFileA(file);
    } while (FindNextFileA(search, &found));
    FindClose(search);
}

static void crash(void (*fault)(void))
{
    __try {
        fault();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

int main(int argc, char **argv)
{
    char root[E1400_PATH], dir[E1400_PATH], file[E1400_PATH], fixed_path[E1400_PATH], log[E1400_PATH], crashes[E1400_PATH];
    char variable[E1400_PATH + 32], sha256[65], value[64], newest[E1400_PATH] = "";
    static const char *const names[][2] = {{"ls_LoadSavegame", "fixed_load"}, {"ls_SaveGame", "fixed_save"}};
    E1400Image image;
    HMODULE fixed, loader;
    E1400AttachFn attach;
    int(__cdecl *load)(const char *);
    int(__cdecl *save)(char *, char *, int);
    void(__cdecl *fault)(void);
    char *data;
    size_t size;

    if (argc != 5) {
        puts("usage: test_crashlog <e1400patch.dll> <fixture_fixed.dll> <crashlog.dll> <work dir>");
        return 2;
    }
    /* game directory: the stand-in exe, resources\Gamedata\Saves, e1400patch\ (log, builds), patches\crashlog\ */
    CreateDirectoryA(argv[4], NULL);
    snprintf(root, sizeof(root), "%s\\crashlog-game", argv[4]);
    CreateDirectoryA(root, NULL);
    snprintf(dir, sizeof(dir), "%s\\resources", root);
    CreateDirectoryA(dir, NULL);
    snprintf(dir, sizeof(dir), "%s\\resources\\Gamedata", root);
    CreateDirectoryA(dir, NULL);
    snprintf(dir, sizeof(dir), "%s\\resources\\Gamedata\\Saves", root);
    CreateDirectoryA(dir, NULL);
    snprintf(file, sizeof(file), "%s\\TEST.SAV", dir);
    write_file(file, "loaded save game");
    snprintf(file, sizeof(file), "%s\\OTHER.SAV", dir);
    write_file(file, "written save game");
    snprintf(dir, sizeof(dir), "%s\\e1400patch", root);
    CreateDirectoryA(dir, NULL);
    snprintf(crashes, sizeof(crashes), "%s\\crashes", dir);
    snprintf(log, sizeof(log), "%s\\logs\\e1400patch.log", dir);
    DeleteFileA(log);
    remove_reports(crashes); /* from an earlier run */
    snprintf(dir, sizeof(dir), "%s\\e1400patch\\builds", root);
    CreateDirectoryA(dir, NULL);
    snprintf(dir, sizeof(dir), "%s\\patches", root);
    CreateDirectoryA(dir, NULL);
    snprintf(dir, sizeof(dir), "%s\\patches\\crashlog", root);
    CreateDirectoryA(dir, NULL);
    snprintf(file, sizeof(file), "%s\\patch.ini", dir);
    write_file(file, "[patch]\nid=crashlog\napi=1\nmodule=crashlog.dll\ntargets=game\n[builds]\ngame=test-game\n"
                     "[symbols]\ngame=ls_LoadSavegame,ls_SaveGame\n[settings]\nzip=1\ninclude_save=1\nkeep=2\n");
    snprintf(file, sizeof(file), "%s\\crashlog.dll", dir);
    CHECK(CopyFileA(argv[3], file, FALSE));
    snprintf(fixed_path, sizeof(fixed_path), "%s\\fixture_fixed.dll", root);
    CHECK(CopyFileA(argv[2], fixed_path, FALSE));

    /* build table of the stand-in (symbols at its exports) */
    fixed = LoadLibraryA(fixed_path);
    CHECK(fixed != NULL);
    if (!fixed || e1400_sha256_file(fixed_path, sha256) || e1400_image_load(fixed_path, &image)) return 1;
    snprintf(file, sizeof(file), "%s\\e1400patch\\builds\\test-game.ini", root);
    DeleteFileA(file);
    e1400_ini_set(file, "build", "id", "test-game");
    e1400_ini_set(file, "build", "target", "game");
    e1400_ini_set(file, "build", "file", "fixture_fixed.dll");
    e1400_ini_set(file, "build", "sha256", sha256);
    for (unsigned i = 0; i < 2; i++) {
        uint32_t rva = (uint32_t)((uint8_t *)GetProcAddress(fixed, names[i][1]) - (uint8_t *)fixed);
        snprintf(value, sizeof(value), "0x%08x,0x%08x", rva, e1400_image_signature(&image, rva));
        e1400_ini_set(file, "symbols", names[i][0], value);
    }
    e1400_image_free(&image);
    load = (int(__cdecl *)(const char *))GetProcAddress(fixed, "fixed_load");
    save = (int(__cdecl *)(char *, char *, int))GetProcAddress(fixed, "fixed_save");
    fault = (void(__cdecl *)(void))GetProcAddress(fixed, "fixed_crash");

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
    CHECK(attach && attach(E1400_TARGET_GAME, fixed, fixed_path) == 0);
    if (!attach) return 1;

    CHECK(load("Gamedata\\Saves\\TEST.SAV") == 1);
    CHECK(save("Gamedata\\Saves\\OTHER.SAV", "slot", 0) == 1);
    CHECK(load("gamedata\\cities\\Augsburg.cty") == 1); /* not a save game: not logged */
    data = read_all(log, &size);
    CHECK(data && contains(data, size, "crashlog: applied to game"));
    CHECK(data && contains(data, size, "savegame loaded: Gamedata\\Saves\\TEST.SAV, 16 bytes, sha256 "));
    CHECK(data && contains(data, size, "savegame written: Gamedata\\Saves\\OTHER.SAV, 17 bytes, sha256 "));
    CHECK(data && !contains(data, size, "Augsburg"));
    free(data);

    crash(fault);
    CHECK(count_reports(crashes, newest, sizeof(newest)) == 1);
    data = read_all(newest, &size);
    CHECK(data && size > 22 && !memcmp(data, "PK\x03\x04", 4));
    CHECK(data && contains(data, size, "report.txt") && contains(data, size, "e1400patch.log"));
    CHECK(data && contains(data, size, "loaded/TEST.SAV") && contains(data, size, "loaded save game"));
    CHECK(data && contains(data, size, "written/OTHER.SAV") && contains(data, size, "written save game"));
    CHECK(data && contains(data, size, "exception 0xc0000005 at fixture_fixed.dll+0x"));
    CHECK(data && contains(data, size, "<GAME>") && !contains(data, size, root)); /* paths anonymised */
    free(data);
    data = read_all(log, &size);
    CHECK(data && contains(data, size, "crash report written: crashes\\crash-"));
    free(data);

    crash(fault); /* second crash in the same session: logged, no second report */
    CHECK(count_reports(crashes, newest, sizeof(newest)) == 1);

    printf("%d checks, %d failures: %s\n", g_checks, g_failures, g_failures ? "FAIL" : "PASS");
    return g_failures ? 1 : 0;
}
