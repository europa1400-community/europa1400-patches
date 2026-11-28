/* End-to-end launch against our own executable: game target identification,
 * pre-main import hook, disabled/unknown builds, missing runtime and failed init. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "e1400core.h"

static int failures;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); failures++; } } while (0)
static char game[E1400_PATH], loader_dir[E1400_PATH], launcher[E1400_PATH];
static void path(char *out, const char *relative) { e1400_path_join(out, E1400_PATH, game, relative); }
static void write_text(const char *relative, const char *text)
{
    char file[E1400_PATH];
    FILE *stream;
    path(file, relative);
    stream = fopen(file, "w");
    CHECK(stream != NULL);
    if (stream) { fputs(text, stream); fclose(stream); }
}
static void copy(const char *source, const char *relative)
{
    char file[E1400_PATH];
    path(file, relative);
    CHECK(CopyFileA(source, file, FALSE));
}
static DWORD launch(void)
{
    STARTUPINFOA startup = {0};
    PROCESS_INFORMATION child = {0};
    char command[3 * E1400_PATH];
    DWORD code = 999;
    snprintf(command, sizeof(command), "\"%s\" \"%s\\fixture game.exe\"", launcher, game);
    startup.cb = sizeof(startup);
    if (!CreateProcessA(launcher, command, NULL, NULL, FALSE, 0, NULL, game, &startup, &child)) {
        CHECK(0); return code;
    }
    if (WaitForSingleObject(child.hProcess, 110000) != WAIT_OBJECT_0) {
        TerminateProcess(child.hProcess, 1);
        CHECK(0);
    }
    GetExitCodeProcess(child.hProcess, &code);
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    return code;
}
static void run_game(int patched)
{
    char file[E1400_PATH], text[32] = "";
    FILE *stream = NULL;
    path(file, "game-result.txt");
    DeleteFileA(file);
    CHECK(launch() == 0);
    for (int i = 0; i < 100; i++) {
        stream = fopen(file, "r");
        if (stream) {
            if (fgets(text, sizeof(text), stream)) { fclose(stream); stream = NULL; break; }
            fclose(stream); stream = NULL;
        }
        Sleep(50);
    }
    CHECK(text[0]);
    {
        unsigned long ticks = 0, pid = 0, startup = 0;
        HANDLE process;
        CHECK(sscanf(text, "%lu %lu %lu", &ticks, &pid, &startup) == 3);
        CHECK(startup == (patched ? 99u : 7u));
        process = OpenProcess(SYNCHRONIZE, FALSE, pid);
        if (process) {
            CHECK(WaitForSingleObject(process, 5000) == WAIT_OBJECT_0);
            CloseHandle(process);
        }
    }
    CHECK((strtoul(text, NULL, 10) == 4242) == patched);
}
int main(int argc, char **argv)
{
    char dir[E1400_PATH], sha[65], table[512], value[64];
    HMODULE mapped;
    E1400Image image;
    uint32_t rva, original_value = 7;
    if (argc != 7) return 2;
    CHECK(GetFullPathNameA(argv[6], sizeof(game), game, NULL));
    CreateDirectoryA(game, NULL);
    path(dir, "launch test");
    CreateDirectoryA(dir, NULL);
    strcpy(game, dir);
    path(loader_dir, "e1400patch"); CreateDirectoryA(loader_dir, NULL);
    path(dir, "e1400patch\\builds"); CreateDirectoryA(dir, NULL);
    path(dir, "patches"); CreateDirectoryA(dir, NULL);
    path(dir, "patches\\launch-fixture"); CreateDirectoryA(dir, NULL);
    copy(argv[1], "e1400patch\\e1400patch-launch.exe");
    copy(argv[2], "e1400patch\\e1400patch.dll");
    copy(argv[3], "fixture game.exe");
    copy(argv[4], "patches\\launch-fixture\\fixture.dll");
    path(launcher, "e1400patch\\e1400patch-launch.exe");
    path(dir, "fixture game.exe"); CHECK(!e1400_sha256_file(dir, sha));
    snprintf(table, sizeof(table), "[build]\nid=fixture-game\ntarget=game\nsha256=%s\n", sha);
    write_text("e1400patch\\builds\\game.ini", table);
    mapped = LoadLibraryExA(dir, NULL, DONT_RESOLVE_DLL_REFERENCES);
    CHECK(mapped != NULL);
    CHECK(!e1400_image_load(dir, &image));
    rva = (uint32_t)((uint8_t *)GetProcAddress(mapped, "startup_values") - (uint8_t *)mapped);
    snprintf(value, sizeof(value), "0x%08x,0x%08x", rva, e1400_image_signature(&image, rva));
    path(dir, "e1400patch\\builds\\game.ini");
    CHECK(!e1400_ini_set(dir, "symbols", "startup_values", value));
    e1400_image_free(&image);
    FreeLibrary(mapped);
    write_text("patches\\launch-fixture\\patch.ini", "[patch]\nid=launch-fixture\napi=2\nmodule=fixture.dll\n"
               "targets=game\n[builds]\ngame=fixture-game\n[symbols]\ngame=startup_values\n");
    snprintf(value, sizeof(value), "0x%08x", e1400_fnv1a(&original_value, sizeof(original_value)));
    path(dir, "patches\\launch-fixture\\patch.ini");
    CHECK(!e1400_ini_set(dir, "settings", "expected_hash", value));
    write_text("e1400patch\\e1400patch.ini", "[patches]\nlaunch-fixture=1\n");
    run_game(1);
    write_text("e1400patch\\e1400patch.ini", "[patches]\nlaunch-fixture=0\n");
    run_game(0);
    write_text("e1400patch\\e1400patch.ini", "[patches]\nlaunch-fixture=1\n");
    write_text("e1400patch\\builds\\game.ini", "[build]\nid=fixture-game\ntarget=game\nsha256=unknown\n");
    run_game(0);
    copy(argv[5], "e1400patch\\e1400patch.dll");
    path(dir, "game-result.txt"); DeleteFileA(dir);
    CHECK(launch() != 0);
    CHECK(GetFileAttributesA(dir) == INVALID_FILE_ATTRIBUTES);
    path(dir, "e1400patch\\e1400patch.dll"); DeleteFileA(dir);
    path(dir, "game-result.txt"); DeleteFileA(dir);
    CHECK(launch() != 0);
    CHECK(GetFileAttributesA(dir) == INVALID_FILE_ATTRIBUTES);
    printf("launch: %d failure(s)\n", failures);
    return failures ? 1 : 0;
}
