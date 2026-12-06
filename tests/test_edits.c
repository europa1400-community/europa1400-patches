/* Every CTest case is a fresh process/runtime. Fault injection exists only in
 * fixture_test_loader; the shipped runtime has no fault-control exports. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "e1400core.h"

static int checks, failures;
#define CHECK(x) do { checks++; if (!(x)) { failures++; fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); } } while (0)
static char root[E1400_PATH], config[E1400_PATH], patches[E1400_PATH], builds[E1400_PATH], log_file[E1400_PATH];
static void dir(const char *name)
{
    char path[E1400_PATH];
    e1400_path_join(path, sizeof(path), root, name);
    CreateDirectoryA(path, NULL);
}
static void env(const char *key, const char *value)
{
    CHECK(SetEnvironmentVariableA(key, value));
}
static int log_contains(const char *text)
{
    char line[1024];
    FILE *file = fopen(log_file, "r");
    int found = 0;
    if (!file) return 0;
    while (fgets(line, sizeof(line), file)) if (strstr(line, text)) found = 1;
    fclose(file);
    return found;
}
static HMODULE install(const char *dll, const char *id, const char *mode, const char *site,
                       unsigned offset, unsigned length, uint32_t hash, const char *requires, int order)
{
    char folder[E1400_PATH], manifest[E1400_PATH], destination[E1400_PATH], number[32];
    e1400_path_join(folder, sizeof(folder), patches, id);
    CreateDirectoryA(folder, NULL);
    e1400_path_join(manifest, sizeof(manifest), folder, "patch.ini");
    DeleteFileA(manifest);
    e1400_ini_set(manifest, "patch", "id", id);
    e1400_ini_set(manifest, "patch", "module", "fixture_edit_patch.dll");
    e1400_ini_set(manifest, "patch", "api", "2");
    e1400_ini_set(manifest, "patch", "targets", "server");
    e1400_ini_set(manifest, "patch", "requires", requires);
    snprintf(number, sizeof(number), "%d", order);
    e1400_ini_set(manifest, "patch", "order", number);
    e1400_ini_set(manifest, "builds", "server", "edits-target");
    e1400_ini_set(manifest, "symbols", "server", "edit_cells,target_add,edit_boundary,edit_iat,hotpatch_entry,hotpatch_above");
    e1400_ini_set(manifest, "settings", "mode", mode);
    e1400_ini_set(manifest, "settings", "site", site);
    snprintf(number, sizeof(number), "%u", offset);
    e1400_ini_set(manifest, "settings", "offset", number);
    snprintf(number, sizeof(number), "%u", length);
    e1400_ini_set(manifest, "settings", "length", number);
    snprintf(number, sizeof(number), "0x%08x", hash);
    e1400_ini_set(manifest, "settings", "hash", number);
    e1400_path_join(destination, sizeof(destination), folder, "fixture_edit_patch.dll");
    CHECK(CopyFileA(dll, destination, FALSE));
    /* Preload it so the harness can query its observations afterwards. */
    return LoadLibraryA(destination);
}
int main(int argc, char **argv)
{
    HMODULE target, loader, patch, second = NULL;
    E1400AttachFn attach;
    E1400DetachFn detach;
    E1400Result (__cdecl *observed)(void), (__cdecl *late)(void);
    void (__cdecl *inject)(int, unsigned);
    int (__cdecl *add)(int, int);
    DWORD (__cdecl *ticks)(void);
    E1400Image image;
    char path[E1400_PATH], value[128], sha[65];
    const char *scenario, *mode = "success", *site = "edit_cells";
    unsigned offset = 0, length = 4;
    int fault = 0, success = 1, expected = E1400_OK;
    unsigned char *cells, *address, before[16], live[16], *pages, *hotpatch;
    DWORD hotpatch_protection = 0;
    uint32_t hash, rva;
    MEMORY_BASIC_INFORMATION first_page, second_page, after_page;
    DWORD old_first = 0, old_second = 0;
    if (argc != 6) return 2;
    scenario = argv[5];
    if (!strcmp(scenario, "fatal_rollback")) {
        STARTUPINFOA startup = {0};
        PROCESS_INFORMATION child = {0};
        char command[6 * E1400_PATH];
        DWORD code = 0;
        startup.cb = sizeof(startup);
        snprintf(command, sizeof(command), "\"%s\" \"%s\" \"%s\" \"%s\" \"%s\" fatal_child",
                 argv[0], argv[1], argv[2], argv[3], argv[4]);
        CHECK(CreateProcessA(argv[0], command, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &child));
        if (!child.hProcess) return 1;
        CHECK(WaitForSingleObject(child.hProcess, 15000) == WAIT_OBJECT_0);
        GetExitCodeProcess(child.hProcess, &code);
        if (code == STILL_ACTIVE) TerminateProcess(child.hProcess, 1);
        CloseHandle(child.hThread); CloseHandle(child.hProcess);
        CHECK(code == ERROR_DLL_INIT_FAILED);
        snprintf(log_file, sizeof(log_file), "%s/edits/fatal_child/test.log", argv[4]);
        CHECK(log_contains("fatal: cannot restore"));
        return failures ? 1 : 0;
    }
    CreateDirectoryA(argv[4], NULL);
    snprintf(path, sizeof(path), "%s/edits", argv[4]); CreateDirectoryA(path, NULL);
    CHECK(GetFullPathNameA(path, sizeof(root), root, NULL));
    snprintf(path, sizeof(path), "%s\\%s", root, scenario); CreateDirectoryA(path, NULL); strcpy(root, path);
    dir("patches"); dir("mods"); dir("builds");
    e1400_path_join(patches, sizeof(patches), root, "patches");
    e1400_path_join(builds, sizeof(builds), root, "builds");
    e1400_path_join(config, sizeof(config), root, "e1400patch.ini"); DeleteFileA(config);
    e1400_path_join(log_file, sizeof(log_file), root, "test.log"); DeleteFileA(log_file);
    env("E1400PATCH_GAME_DIR", root); env("E1400PATCH_CONFIG", config);
    env("E1400PATCH_PATCHES_DIR", patches); env("E1400PATCH_BUILDS_DIR", builds);
    e1400_path_join(path, sizeof(path), root, "mods"); env("E1400PATCH_MODS_DIR", path);
    env("E1400PATCH_LOG", log_file);
    target = LoadLibraryA(argv[2]); CHECK(target != NULL); if (!target) return 1;
    add = (int (__cdecl *)(int, int))GetProcAddress(target, "target_add");
    ticks = (DWORD (__cdecl *)(void))GetProcAddress(target, "target_ticks");
    cells = (unsigned char *)GetProcAddress(target, "edit_cells");
    pages = (unsigned char *)GetProcAddress(target, "edit_pages");
    hotpatch = (unsigned char *)GetProcAddress(target, "hotpatch_code");
    CHECK(add && ticks && cells && pages && hotpatch);
    CHECK(!e1400_image_load(argv[2], &image)); CHECK(!e1400_sha256_file(argv[2], sha));
    e1400_path_join(path, sizeof(path), builds, "edits-target.ini"); DeleteFileA(path);
    e1400_ini_set(path, "build", "id", "edits-target"); e1400_ini_set(path, "build", "target", "server");
    e1400_ini_set(path, "build", "sha256", sha);
    {
        const char *names[] = {"edit_cells", "target_add", "edit_pointer", "edit_boundary", "edit_iat", "hotpatch_entry", "hotpatch_above"};
        void *addresses[] = {cells, (void *)add, (void *)GetProcAddress(target, "edit_pointer"), pages + 4092,
            e1400_iat_slot(target, "KERNEL32.dll", "GetTickCount"), hotpatch + 5, hotpatch + 4};
        for (unsigned i = 0; i < 7; i++) {
            rva = (uint32_t)((uint8_t *)addresses[i] - (uint8_t *)target);
            snprintf(value, sizeof(value), "0x%08x,0x%08x", rva, e1400_image_signature(&image, rva));
            e1400_ini_set(path, "symbols", names[i], value);
        }
    }
    int local_symbols = !strncmp(scenario, "local_", 6);
    if (local_symbols) {
        mode = "local_mixed";
        success = !strcmp(scenario, "local_symbols");
    }
    if (!strcmp(scenario, "bad_hash")) { mode = scenario; expected = E1400_ERROR_SIGNATURE; success = 0; }
    if (!strcmp(scenario, "fail_apply")) { mode = scenario; success = 0; }
    if (!strcmp(scenario, "overlap")) { mode = scenario; expected = E1400_ERROR_CONFLICT; success = 0; }
    if (!strcmp(scenario, "bad_size") || !strcmp(scenario, "bad_flags") || !strcmp(scenario, "null_data") || !strcmp(scenario, "bad_data")) {
        mode = scenario; expected = E1400_ERROR_ARGUMENT; success = 0;
    }
    if (!strcmp(scenario, "wrong_target")) { mode = scenario; expected = E1400_ERROR_TARGET; success = 0; }
    if (!strcmp(scenario, "undeclared")) { mode = scenario; expected = E1400_ERROR_SYMBOL; success = 0; }
    if (!strcmp(scenario, "empty") || !strcmp(scenario, "too_long") || !strcmp(scenario, "overflow")) {
        mode = "edit_only"; expected = E1400_ERROR_RANGE; success = 0;
        if (!strcmp(scenario, "empty")) length = 0;
        if (!strcmp(scenario, "too_long")) length = 17;
        if (!strcmp(scenario, "overflow")) offset = UINT32_MAX;
    }
    if (!strcmp(scenario, "hook_then_edit") || !strcmp(scenario, "edit_then_hook")) {
        mode = scenario; site = "target_add"; offset = 1; length = 1;
        expected = E1400_ERROR_CONFLICT; success = 0;
    }
    if (!strcmp(scenario, "relocation")) { mode = "edit_only"; site = "edit_pointer"; expected = E1400_ERROR_RANGE; success = 0; }
    if (!strcmp(scenario, "iat")) { mode = "edit_only"; site = "edit_iat"; expected = E1400_ERROR_RANGE; success = 0; }
    if (!strcmp(scenario, "hotpatch")) {
        mode = scenario; site = "hotpatch_above"; length = 1;
        expected = E1400_ERROR_CONFLICT; success = 0;
        CHECK(VirtualProtect(hotpatch, 64, PAGE_EXECUTE_READWRITE, &hotpatch_protection));
    }
    if (!strcmp(scenario, "tampered_relocation")) {
        unsigned char *pointer = (unsigned char *)GetProcAddress(target, "edit_pointer");
        pointer[0] ^= 1;
        mode = "relocation_probe";
        expected = E1400_ERROR_SIGNATURE; success = 0;
    }
    if (!strcmp(scenario, "future_size")) mode = scenario;
    if (!strcmp(scenario, "external_change")) { mode = scenario; success = 0; }
    if (!strcmp(scenario, "protect_fail")) fault = 1;
    if (!strcmp(scenario, "write_fail")) fault = 2;
    if (!strcmp(scenario, "flush_fail")) fault = 3;
    if (!strcmp(scenario, "restore_fail")) fault = 4;
    if (!strcmp(scenario, "hook_fail")) fault = 5;
    if (!strcmp(scenario, "fatal_child")) fault = 2;
    if (fault) { mode = fault == 5 ? "late_hook" : "mixed"; success = 0; }
    if (!strcmp(scenario, "cross_page")) { site = "edit_boundary"; length = 8; mode = "edit_only"; }
    address = cells;
    if (!strcmp(site, "target_add")) address = (unsigned char *)add;
    if (!strcmp(site, "edit_pointer")) address = (unsigned char *)GetProcAddress(target, "edit_pointer");
    if (!strcmp(site, "edit_iat")) address = (unsigned char *)e1400_iat_slot(target, "KERNEL32.dll", "GetTickCount");
    if (!strcmp(site, "edit_boundary")) address = pages + 4092;
    if (!strcmp(site, "hotpatch_above")) address = hotpatch + 4;
    if (!strcmp(scenario, "tampered_symbol")) {
        address[15] ^= 1;
        success = 0;
        expected = E1400_ERROR_SIGNATURE;
    }
    memcpy(before, address, sizeof(before));
    hash = e1400_fnv1a(address + (offset < 16 ? offset : 0), length && length <= 16 ? length : 4);
    patch = install(argv[3], "edit", mode, site, offset, length, hash, "", 100);
    CHECK(patch != NULL);
    if (local_symbols) {
        char folder[E1400_PATH], manifest[E1400_PATH], local_table[E1400_PATH];
        e1400_path_join(folder, sizeof(folder), patches, "edit");
        e1400_path_join(manifest, sizeof(manifest), folder, "patch.ini");
        e1400_ini_set(manifest, "patch", "api", "3");
        e1400_path_join(folder, sizeof(folder), patches, "edit/builds");
        CreateDirectoryA(folder, NULL);
        e1400_path_join(local_table, sizeof(local_table), folder, "edits-target.ini");
        DeleteFileA(local_table);
        CHECK(!e1400_ini_set(local_table, "build", "id", "edits-target"));
        CHECK(!e1400_ini_set(local_table, "build", "target", "server"));
        CHECK(!e1400_ini_set(local_table, "build", "sha256", sha));
        const char *names[] = {"edit_cells", "target_add"};
        for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
            e1400_ini_get(path, "symbols", names[i], "", value, sizeof(value));
            CHECK(value[0] && !e1400_ini_set(local_table, "symbols", names[i], value));
            CHECK(!e1400_ini_set(path, "symbols", names[i], NULL));
        }
        if (!strcmp(scenario, "local_wrong_build"))
            e1400_ini_set(local_table, "build", "sha256", "0000000000000000000000000000000000000000000000000000000000000000");
        if (!strcmp(scenario, "local_bad_signature")) {
            rva = (uint32_t)(cells - (uint8_t *)target);
            snprintf(value, sizeof(value), "0x%08x,0x%08x", rva, e1400_image_signature(&image, rva) ^ 1);
            e1400_ini_set(local_table, "symbols", "edit_cells", value);
        }
    }
    if (!strcmp(scenario, "relocation")) {
        e1400_path_join(path, sizeof(path), patches, "edit\\patch.ini");
        e1400_ini_set(path, "symbols", "server", "edit_pointer");
    }
    if (!strcmp(scenario, "conflict")) second = install(argv[3], "second", "edit_only", site, 0, 4, hash, "", 200);
    if (!strcmp(scenario, "dependency")) {
        /* The dependent has a lower order: it must wait for edit, then conflict-free edit offset 8. */
        second = install(argv[3], "dependent", "edit_only", site, 8, 4, e1400_fnv1a(cells + 8, 4), "edit", 1);
    }
    if (!strcmp(scenario, "failed_dependency")) {
        e1400_path_join(path, sizeof(path), patches, "edit\\patch.ini");
        e1400_ini_set(path, "settings", "mode", "bad_hash");
        second = install(argv[3], "dependent", "edit_only", site, 8, 4, e1400_fnv1a(cells + 8, 4), "edit", 200);
        success = 0; expected = E1400_ERROR_SIGNATURE;
    }
    if (!strcmp(scenario, "cycle")) {
        e1400_path_join(path, sizeof(path), patches, "edit\\patch.ini");
        e1400_ini_set(path, "patch", "requires", "dependent");
        second = install(argv[3], "dependent", "edit_only", site, 8, 4, e1400_fnv1a(cells + 8, 4), "edit", 200);
        success = 0;
    }
    if (!strcmp(scenario, "failed_dependency_load")) {
        e1400_path_join(path, sizeof(path), patches, "edit\\patch.ini");
        e1400_ini_set(path, "patch", "module", "missing.dll");
        second = install(argv[3], "dependent", "edit_only", site, 8, 4, e1400_fnv1a(cells + 8, 4), "edit", 200);
        success = 0;
    }
    if (!strcmp(scenario, "cross_page")) {
        CHECK(!((uintptr_t)pages % 4096));
        CHECK(VirtualProtect(pages, 4096, PAGE_READONLY, &old_first));
        CHECK(VirtualProtect(pages + 4096, 4096, PAGE_EXECUTE_READ, &old_second));
        VirtualQuery(address, &first_page, sizeof(first_page));
        VirtualQuery(address + 4, &second_page, sizeof(second_page));
    }
    loader = LoadLibraryA(argv[1]); CHECK(loader != NULL); if (!loader) return 1;
    attach = (E1400AttachFn)GetProcAddress(loader, E1400_ATTACH_EXPORT);
    detach = (E1400DetachFn)GetProcAddress(loader, E1400_DETACH_EXPORT);
    inject = (void (__cdecl *)(int, unsigned))GetProcAddress(loader, "e1400_test_fail_operation");
    CHECK(attach && detach);
    if (!strcmp(scenario, "production")) CHECK(inject == NULL);
    if (fault) CHECK(inject != NULL);
    if (fault) inject(fault, !strcmp(scenario, "fatal_child") ? 0x80000002u : fault == 5 ? 1u : 2u); /* fail the edit after a function hook and IAT write have committed */
    CHECK(!attach(E1400_TARGET_SERVER, target, argv[2]));
    observed = (E1400Result (__cdecl *)(void))GetProcAddress(patch, "fixture_result");
    late = (E1400Result (__cdecl *)(void))GetProcAddress(patch, "fixture_late_edit");
    CHECK(observed && late);
    if (strcmp(scenario, "edit_then_hook")) CHECK(observed() == expected);
    else CHECK(observed() != E1400_OK);
    if (strcmp(scenario, "cycle") && strcmp(scenario, "failed_dependency_load") && (!local_symbols || success))
        CHECK(late() == E1400_ERROR_PHASE);
    if (!strcmp(scenario, "local_wrong_build")) CHECK(log_contains("invalid patch-local table"));
    if (!strcmp(scenario, "local_bad_signature")) CHECK(log_contains("invalid signature for patch-local symbol"));
    if (local_symbols && success) CHECK(add(2, 3) == 105);
    memcpy(live, address, sizeof(live));
    if (success) {
        for (unsigned i = 0; i < length; i++) CHECK(live[offset + i] == 0x5a);
        if (!strcmp(mode, "success") || !strcmp(mode, "future_size")) {
            /* future_size intentionally installs no import hook */
            if (!strcmp(mode, "success")) CHECK(ticks() == 4242);
        }
        CHECK(log_contains("edit: applied to server"));
    } else if (!strcmp(scenario, "external_change")) {
        CHECK(live[0] == (unsigned char)(before[0] ^ 1));
        CHECK(log_contains("commit to server failed"));
    } else CHECK(!memcmp(live, before, sizeof(live)));
    if (!success) { CHECK(add(2, 3) == 5); CHECK(ticks() != 4242); }
    if (fault) CHECK(log_contains("changes rolled back"));
    if (!strcmp(scenario, "conflict")) {
        E1400Result (__cdecl *other)(void) = (E1400Result (__cdecl *)(void))GetProcAddress(second, "fixture_result");
        CHECK(other() == E1400_ERROR_CONFLICT);
    }
    if (!strcmp(scenario, "dependency")) CHECK(cells[8] == 0x5a);
    if (!strcmp(scenario, "failed_dependency")) {
        CHECK(cells[8] == 0); CHECK(log_contains("required patch did not apply"));
    }
    if (!strcmp(scenario, "cycle")) CHECK(log_contains("unresolved or cyclic dependency"));
    if (!strcmp(scenario, "failed_dependency_load")) CHECK(log_contains("required patch did not apply"));
    detach(E1400_TARGET_SERVER);
    if (strcmp(scenario, "external_change")) CHECK(!memcmp(address, before, sizeof(before)));
    CHECK(add(2, 3) == 5); CHECK(ticks() != 4242);
    if (!strcmp(scenario, "cross_page")) {
        DWORD ignored;
        VirtualQuery(address, &after_page, sizeof(after_page)); CHECK(after_page.Protect == first_page.Protect);
        VirtualQuery(address + 4, &after_page, sizeof(after_page)); CHECK(after_page.Protect == second_page.Protect);
        CHECK(VirtualProtect(pages, 4096, old_first, &ignored));
        CHECK(VirtualProtect(pages + 4096, 4096, old_second, &ignored));
    }
    if (!strcmp(scenario, "success")) {
        CHECK(!attach(E1400_TARGET_SERVER, target, argv[2])); CHECK(cells[0] == 0x5a);
        detach(E1400_TARGET_SERVER); CHECK(!memcmp(cells, before, sizeof(before)));
    }
    if (hotpatch_protection) {
        DWORD ignored;
        CHECK(VirtualProtect(hotpatch, 64, hotpatch_protection, &ignored));
    }
    e1400_image_free(&image);
    printf("%s: %d checks, %d failures\n", scenario, checks, failures);
    return failures ? 1 : 0;
}
