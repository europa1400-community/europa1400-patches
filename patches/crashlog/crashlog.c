/* Crash log (crashlog) for the game executable.
 *
 * Own code only (docs/legal.md). Crash reports of this game are hard to act on: there is no log, and the crash usually
 * depends on the save game that was played. This patch writes what is needed to reproduce a crash:
 *
 * - Savegames: every save game the game loads (ls_LoadSavegame) or writes (ls_SaveGame) is logged with path, size and
 *   SHA-256, so a crash can be matched to the save it came from.
 * - Crashes: a vectored exception handler logs fatal exceptions (access violation, illegal instruction, division by zero,
 *   stack overflow, ...): code, address as module + offset, thread, registers and return address candidates on the stack.
 * - Crash report: after a crash in the game's code (or any exception nobody handles) the patch writes
 *   e1400patch\crashes\crash-<date>-<time>.zip with this session's loader log, a short report and the last loaded and the
 *   last written save game. Players send that one file. Paths in the zip are anonymised (game folder, user profile, home
 *   directory, user and computer name).
 *
 * The exception handler sees exceptions before the game's own handlers ("first chance"). The game does not use exceptions
 * for its normal work, so a fatal exception in its code is treated as the crash; exceptions in other modules (graphics
 * driver, Wine) are only logged unless nobody handles them. The report is written on a separate thread (the crashing thread
 * may have no stack left) with a time limit, so a stuck report never keeps the game from ending. */
#include <windows.h>
#include <bcrypt.h>
#include <shlwapi.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "e1400patch/patch_api.h"

#define LOGGED_MAX 10
#define STACK_SCAN_WORDS 2048
#define STACK_SCAN_HITS 32
#define LOG_TAIL_MAX (1024 * 1024)

typedef int(__cdecl *LoadSavegameFn)(const char *path);
typedef int(__cdecl *SaveGameFn)(char *path, char *slot, int flags);

static const E1400PatchApi *g_api;
static LoadSavegameFn g_load_savegame;
static SaveGameFn g_save_game;
static int g_write_zip, g_include_save, g_keep;
static char g_game_dir[MAX_PATH], g_loader_dir[MAX_PATH], g_build[64];
static char g_last_loaded[MAX_PATH], g_last_written[MAX_PATH];
static const uint8_t *g_exe_begin, *g_exe_end, *g_code_begin, *g_code_end;
static DWORD g_main_thread;
static void *g_handler;
static LPTOP_LEVEL_EXCEPTION_FILTER g_previous_filter;
static volatile LONG g_logged, g_reported;
static CRITICAL_SECTION g_lock; /* last save paths */

/* ---- helpers ----------------------------------------------------------------------------------------------------------- */

static int ends_with_sav(const char *path)
{
    size_t n = path ? strlen(path) : 0;
    return n > 4 && !_stricmp(path + n - 4, ".sav");
}

static const char *base_name(const char *path)
{
    const char *slash = strrchr(path, '\\'), *other = strrchr(path, '/');
    if (other > slash) slash = other;
    return slash ? slash + 1 : path;
}

/* SHA-256 of a file (hex) and its size; -1 when it cannot be read. */
static int hash_file(const char *path, char hex[65], long long *size)
{
    BCRYPT_ALG_HANDLE algorithm = NULL;
    BCRYPT_HASH_HANDLE hash = NULL;
    uint8_t digest[32], buffer[65536];
    FILE *file = fopen(path, "rb");
    size_t n;
    int result = -1;
    hex[0] = 0;
    *size = 0;
    if (!file) return -1;
    if (!BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, NULL, 0) &&
        !BCryptCreateHash(algorithm, &hash, NULL, 0, NULL, 0, 0)) {
        result = 0;
        while (!result && (n = fread(buffer, 1, sizeof(buffer), file)) > 0) {
            *size += (long long)n;
            if (BCryptHashData(hash, buffer, (ULONG)n, 0)) result = -1;
        }
        if (!result && !BCryptFinishHash(hash, digest, sizeof(digest), 0))
            for (int i = 0; i < 32; i++) snprintf(hex + 2 * i, 3, "%02x", digest[i]);
        else
            result = -1;
    }
    if (hash) BCryptDestroyHash(hash);
    if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
    fclose(file);
    return result;
}

/* The game opens save games relative to <game>\resources ("Gamedata\Saves\NAME.SAV"). */
static void savegame_file(const char *game_path, char *out, size_t size)
{
    snprintf(out, size, "%s\\resources\\%s", g_game_dir, game_path);
}

static void log_savegame(const char *what, const char *game_path, char *remember)
{
    char file[MAX_PATH], hex[65];
    long long size;
    if (!ends_with_sav(game_path)) return;
    savegame_file(game_path, file, sizeof(file));
    if (hash_file(file, hex, &size)) {
        g_api->log(g_api, "savegame %s: %s (file not readable)", what, game_path);
        return;
    }
    g_api->log(g_api, "savegame %s: %s, %lld bytes, sha256 %s", what, game_path, size, hex);
    EnterCriticalSection(&g_lock);
    snprintf(remember, MAX_PATH, "%s", file);
    LeaveCriticalSection(&g_lock);
}

/* ---- anonymising ------------------------------------------------------------------------------------------------------ */

/* Replaces every case-insensitive occurrence of what (if at least min_length long) in text. */
static void replace_all(char *text, size_t size, const char *what, const char *with, size_t min_length)
{
    size_t what_length = strlen(what), with_length = strlen(with);
    char *at = text;
    if (what_length < min_length) return;
    while ((at = StrStrIA(at, what)) != NULL) {
        size_t tail = strlen(at + what_length);
        if ((size_t)(at - text) + with_length + tail + 1 > size) return;
        memmove(at + with_length, at + what_length, tail + 1);
        memcpy(at, with, with_length);
        at += with_length;
    }
}

/* Replaces the path segment after each marker ("\Users\", "\home\", "/home/") by a placeholder. */
static void replace_segment_after(char *text, size_t size, const char *marker, const char *with)
{
    size_t marker_length = strlen(marker), with_length = strlen(with);
    char *at = text;
    while ((at = StrStrIA(at, marker)) != NULL) {
        char *segment = at + marker_length, *end = segment;
        size_t tail;
        while (*end && *end != '\\' && *end != '/' && *end != '\r' && *end != '\n' && *end != ' ' && *end != ',') end++;
        tail = strlen(end);
        if (end == segment || !strncmp(segment, with, with_length) || (size_t)(segment - text) + with_length + tail + 1 > size) {
            at = segment;
            continue;
        }
        memmove(segment + with_length, end, tail + 1);
        memcpy(segment, with, with_length);
        at = segment + with_length;
    }
}

static void anonymise(char *text, size_t size)
{
    char value[MAX_PATH];
    DWORD length;
    char other[MAX_PATH];
    replace_all(text, size, g_game_dir, "<GAME>", 4);
    /* the same folder written with the other kind of slash (paths from Wine/Unix tools) */
    snprintf(other, sizeof(other), "%s", g_game_dir);
    for (char *c = other; *c; c++) *c = *c == '\\' ? '/' : *c == '/' ? '\\' : *c;
    replace_all(text, size, other, "<GAME>", 4);
    for (char *c = other; *c; c++)
        if (*c == '/') *c = '\\';
    replace_all(text, size, other, "<GAME>", 4);
    if (GetEnvironmentVariableA("USERPROFILE", value, sizeof(value))) replace_all(text, size, value, "%USERPROFILE%", 4);
    replace_segment_after(text, size, "\\Users\\", "<USER>");
    replace_segment_after(text, size, "\\Documents and Settings\\", "<USER>");
    replace_segment_after(text, size, "\\home\\", "<USER>");
    replace_segment_after(text, size, "/home/", "<USER>");
    length = sizeof(value);
    if (GetUserNameA(value, &length)) replace_all(text, size, value, "<USER>", 3);
    length = sizeof(value);
    if (GetComputerNameA(value, &length)) replace_all(text, size, value, "<COMPUTER>", 3);
}

/* ---- zip (stored entries) --------------------------------------------------------------------------------------------- */

typedef struct ZipEntry {
    char name[96];
    uint32_t crc, size, offset;
} ZipEntry;

typedef struct Zip {
    FILE *file;
    ZipEntry entries[8];
    unsigned count;
    uint16_t time, date;
} Zip;

static uint32_t crc32_of(const uint8_t *data, size_t size)
{
    uint32_t crc = 0xffffffffu;
    for (size_t i = 0; i < size; i++) {
        crc ^= data[i];
        for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1)));
    }
    return ~crc;
}

static void put16(FILE *file, uint16_t value) { fwrite(&value, 2, 1, file); }
static void put32(FILE *file, uint32_t value) { fwrite(&value, 4, 1, file); }

static void zip_add(Zip *zip, const char *name, const void *data, uint32_t size)
{
    ZipEntry *entry;
    uint16_t name_length = (uint16_t)strlen(name);
    if (zip->count == sizeof(zip->entries) / sizeof(zip->entries[0])) return;
    entry = &zip->entries[zip->count++];
    snprintf(entry->name, sizeof(entry->name), "%s", name);
    entry->crc = crc32_of(data, size);
    entry->size = size;
    entry->offset = (uint32_t)ftell(zip->file);
    put32(zip->file, 0x04034b50u);
    put16(zip->file, 20);
    put16(zip->file, 0);
    put16(zip->file, 0); /* stored */
    put16(zip->file, zip->time);
    put16(zip->file, zip->date);
    put32(zip->file, entry->crc);
    put32(zip->file, size);
    put32(zip->file, size);
    put16(zip->file, name_length);
    put16(zip->file, 0);
    fwrite(name, 1, name_length, zip->file);
    fwrite(data, 1, size, zip->file);
}

static void zip_finish(Zip *zip)
{
    uint32_t start = (uint32_t)ftell(zip->file), end;
    for (unsigned i = 0; i < zip->count; i++) {
        const ZipEntry *entry = &zip->entries[i];
        uint16_t name_length = (uint16_t)strlen(entry->name);
        put32(zip->file, 0x02014b50u);
        put16(zip->file, 20);
        put16(zip->file, 20);
        put16(zip->file, 0);
        put16(zip->file, 0);
        put16(zip->file, zip->time);
        put16(zip->file, zip->date);
        put32(zip->file, entry->crc);
        put32(zip->file, entry->size);
        put32(zip->file, entry->size);
        put16(zip->file, name_length);
        put16(zip->file, 0);
        put16(zip->file, 0);
        put16(zip->file, 0);
        put16(zip->file, 0);
        put32(zip->file, 0);
        put32(zip->file, entry->offset);
        fwrite(entry->name, 1, name_length, zip->file);
    }
    end = (uint32_t)ftell(zip->file);
    put32(zip->file, 0x06054b50u);
    put16(zip->file, 0);
    put16(zip->file, 0);
    put16(zip->file, (uint16_t)zip->count);
    put16(zip->file, (uint16_t)zip->count);
    put32(zip->file, end - start);
    put32(zip->file, start);
    put16(zip->file, 0);
}

/* Whole file into memory (NULL when missing or larger than max). */
static uint8_t *read_file(const char *path, uint32_t max, uint32_t *size)
{
    FILE *file = fopen(path, "rb");
    uint8_t *data = NULL;
    long length;
    *size = 0;
    if (!file) return NULL;
    fseek(file, 0, SEEK_END);
    length = ftell(file);
    fseek(file, 0, SEEK_SET);
    if (length >= 0 && (uint32_t)length <= max && (data = malloc((size_t)length + 1)) != NULL) {
        *size = (uint32_t)fread(data, 1, (size_t)length, file);
        data[*size] = 0;
    }
    fclose(file);
    return data;
}

/* This session's part of the loader log (from the last start line on), anonymised. */
static char *session_log(uint32_t *size)
{
    char path[MAX_PATH], *text, *start, *line, *out;
    uint32_t length;
    size_t capacity;
    snprintf(path, sizeof(path), "%s\\logs\\e1400patch.log", g_loader_dir);
    if (!(text = (char *)read_file(path, 64u * 1024 * 1024, &length))) return NULL;
    start = text;
    for (line = text; (line = strstr(line, "] e1400patch ")) != NULL; line++) {
        char *begin = line;
        while (begin > text && begin[-1] != '\n') begin--;
        start = begin;
    }
    if (strlen(start) > LOG_TAIL_MAX) start += strlen(start) - LOG_TAIL_MAX;
    capacity = strlen(start) * 2 + 4096;
    if ((out = malloc(capacity)) != NULL) {
        snprintf(out, capacity, "%s", start);
        anonymise(out, capacity);
        *size = (uint32_t)strlen(out);
    }
    free(text);
    return out;
}

static void add_savegame(Zip *zip, const char *folder, const char *path)
{
    char name[96];
    uint32_t size;
    uint8_t *data;
    if (!path[0] || !(data = read_file(path, 64u * 1024 * 1024, &size))) return;
    snprintf(name, sizeof(name), "%s/%s", folder, base_name(path));
    zip_add(zip, name, data, size);
    free(data);
}

/* Keeps the newest `keep` crash reports. Names sort by date and time. */
static void prune_reports(const char *dir)
{
    char pattern[MAX_PATH], names[64][64], path[MAX_PATH];
    unsigned count = 0;
    WIN32_FIND_DATAA found;
    HANDLE search;
    snprintf(pattern, sizeof(pattern), "%s\\crash-*.zip", dir);
    search = FindFirstFileA(pattern, &found);
    if (search == INVALID_HANDLE_VALUE) return;
    do {
        if (count < 64) snprintf(names[count++], sizeof(names[0]), "%s", found.cFileName);
    } while (FindNextFileA(search, &found));
    FindClose(search);
    qsort(names, count, sizeof(names[0]), (int (*)(const void *, const void *))strcmp);
    for (unsigned i = 0; g_keep > 0 && i + (unsigned)g_keep < count; i++) {
        snprintf(path, sizeof(path), "%s\\%s", dir, names[i]);
        DeleteFileA(path);
    }
}

typedef struct Report {
    char summary[512];
} Report;

static DWORD WINAPI write_report(void *parameter)
{
    const Report *report = parameter;
    char dir[MAX_PATH], path[MAX_PATH], temporary[MAX_PATH], text[2048], value[64], ini[MAX_PATH];
    char loaded[MAX_PATH], written[MAX_PATH];
    SYSTEMTIME now;
    Zip zip = {0};
    char *log;
    uint32_t size;
    GetLocalTime(&now);
    snprintf(dir, sizeof(dir), "%s\\crashes", g_loader_dir);
    CreateDirectoryA(dir, NULL);
    snprintf(path, sizeof(path), "%s\\crash-%04u%02u%02u-%02u%02u%02u.zip", dir, now.wYear, now.wMonth, now.wDay, now.wHour,
             now.wMinute, now.wSecond);
    snprintf(temporary, sizeof(temporary), "%s.part", path);
    if (!(zip.file = fopen(temporary, "wb"))) return 1;
    zip.time = (uint16_t)((now.wHour << 11) | (now.wMinute << 5) | (now.wSecond / 2));
    zip.date = (uint16_t)(((now.wYear - 1980) << 9) | (now.wMonth << 5) | now.wDay);

    EnterCriticalSection(&g_lock);
    snprintf(loaded, sizeof(loaded), "%s", g_last_loaded);
    snprintf(written, sizeof(written), "%s", g_last_written);
    LeaveCriticalSection(&g_lock);
    snprintf(ini, sizeof(ini), "%s\\game.ini", g_game_dir);
    snprintf(text, sizeof(text),
             "e1400patch crash report\r\n"
             "time:          %04u-%02u-%02u %02u:%02u:%02u\r\n"
             "build:         %s\r\n"
             "crash:         %s\r\n"
             "last loaded:   %s\r\n"
             "last written:  %s\r\n",
             now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond, g_build, report->summary,
             loaded[0] ? base_name(loaded) : "-", written[0] ? base_name(written) : "-");
    GetPrivateProfileStringA("General", "Bildmodus", "", value, sizeof(value), ini);
    snprintf(text + strlen(text), sizeof(text) - strlen(text), "game.ini:      Bildmodus=%s historie=%d\r\n", value,
             GetPrivateProfileIntA("Game", "historie", -1, ini));
    anonymise(text, sizeof(text));
    zip_add(&zip, "report.txt", text, (uint32_t)strlen(text));
    if ((log = session_log(&size)) != NULL) {
        zip_add(&zip, "e1400patch.log", log, size);
        free(log);
    }
    if (g_include_save) {
        add_savegame(&zip, "loaded", loaded);
        if (_stricmp(loaded, written)) add_savegame(&zip, "written", written);
    }
    zip_finish(&zip);
    fclose(zip.file);
    MoveFileExA(temporary, path, MOVEFILE_REPLACE_EXISTING);
    g_api->log(g_api, "crash report written: crashes\\%s (send this file to report the crash)", base_name(path));
    prune_reports(dir);
    return 0;
}

static void report_crash(const char *summary)
{
    Report report;
    HANDLE thread;
    if (!g_write_zip || InterlockedExchange(&g_reported, 1)) return;
    snprintf(report.summary, sizeof(report.summary), "%s", summary);
    thread = CreateThread(NULL, 256 * 1024, write_report, &report, 0, NULL);
    if (!thread) return;
    WaitForSingleObject(thread, 10000);
    CloseHandle(thread);
}

/* ---- exceptions ------------------------------------------------------------------------------------------------------- */

static int fatal(DWORD code)
{
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION:
    case EXCEPTION_ILLEGAL_INSTRUCTION:
    case EXCEPTION_PRIV_INSTRUCTION:
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
    case EXCEPTION_STACK_OVERFLOW:
    case EXCEPTION_IN_PAGE_ERROR:
        return 1;
    default:
        return 0;
    }
}

static int readable(const void *address, size_t size)
{
    MEMORY_BASIC_INFORMATION info;
    if (!VirtualQuery(address, &info, sizeof(info)) || info.State != MEM_COMMIT || (info.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
        return 0;
    return (const uint8_t *)address + size <= (const uint8_t *)info.BaseAddress + info.RegionSize;
}

/* "game.exe+0x14c135" (module file name only, no path). */
static void describe_address(const void *address, char *out, size_t size)
{
    HMODULE module = NULL;
    char path[MAX_PATH];
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)address, &module) &&
        GetModuleFileNameA(module, path, sizeof(path)))
        snprintf(out, size, "%s+0x%lx", base_name(path), (unsigned long)((const uint8_t *)address - (const uint8_t *)module));
    else
        snprintf(out, size, "%p (no module)", address);
}

static void log_exception(const EXCEPTION_POINTERS *pointers, const char *kind, char *summary, size_t summary_size)
{
    const EXCEPTION_RECORD *record = pointers->ExceptionRecord;
    const CONTEXT *context = pointers->ContextRecord;
    const uint32_t *stack = (const uint32_t *)(uintptr_t)context->Esp;
    char where[MAX_PATH];
    unsigned hits = 0;
    describe_address(record->ExceptionAddress, where, sizeof(where));
    snprintf(summary, summary_size, "exception 0x%08lx at %s, thread %lu%s", record->ExceptionCode, where,
             GetCurrentThreadId(), GetCurrentThreadId() == g_main_thread ? " (main thread)" : "");
    g_api->log(g_api, "==== %s %s", kind, summary);
    if (record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record->NumberParameters >= 2)
        g_api->log(g_api, "  %s of address %08lx",
                   record->ExceptionInformation[0] == 1 ? "write" : record->ExceptionInformation[0] == 8 ? "execution" : "read",
                   (unsigned long)record->ExceptionInformation[1]);
    g_api->log(g_api, "  EAX=%08lx EBX=%08lx ECX=%08lx EDX=%08lx ESI=%08lx EDI=%08lx EBP=%08lx ESP=%08lx EIP=%08lx",
               context->Eax, context->Ebx, context->Ecx, context->Edx, context->Esi, context->Edi, context->Ebp, context->Esp,
               context->Eip);
    if (record->ExceptionCode == EXCEPTION_STACK_OVERFLOW) return; /* the stack scan would only repeat the recursion */
    /* return address candidates: stack values pointing into the game's code */
    for (unsigned i = 0; i < STACK_SCAN_WORDS && hits < STACK_SCAN_HITS; i++) {
        uint32_t value;
        if (!readable(stack + i, 4)) break;
        value = stack[i];
        if ((const uint8_t *)(uintptr_t)value >= g_code_begin && (const uint8_t *)(uintptr_t)value < g_code_end) {
            g_api->log(g_api, "  stack[esp+0x%04x] = %08lx (exe+0x%lx)", i * 4, (unsigned long)value,
                       (unsigned long)((const uint8_t *)(uintptr_t)value - g_exe_begin));
            hits++;
        }
    }
}

static LONG CALLBACK on_exception(EXCEPTION_POINTERS *pointers)
{
    const uint8_t *address = pointers->ExceptionRecord->ExceptionAddress;
    char summary[512];
    if (!fatal(pointers->ExceptionRecord->ExceptionCode)) return EXCEPTION_CONTINUE_SEARCH;
    if (InterlockedIncrement(&g_logged) > LOGGED_MAX) return EXCEPTION_CONTINUE_SEARCH;
    log_exception(pointers, "exception", summary, sizeof(summary));
    if (address >= g_exe_begin && address < g_exe_end) report_crash(summary);
    return EXCEPTION_CONTINUE_SEARCH;
}

static LONG WINAPI on_unhandled(EXCEPTION_POINTERS *pointers)
{
    char summary[512];
    g_api->log(g_api, "unhandled exception: the game ends");
    log_exception(pointers, "unhandled", summary, sizeof(summary));
    report_crash(summary);
    return g_previous_filter ? g_previous_filter(pointers) : EXCEPTION_CONTINUE_SEARCH;
}

/* ---- savegame hooks --------------------------------------------------------------------------------------------------- */

static int __cdecl load_savegame(const char *path)
{
    int result = g_load_savegame(path);
    log_savegame("loaded", path, g_last_loaded);
    return result;
}

static int __cdecl save_game(char *path, char *slot, int flags)
{
    int result = g_save_game(path, slot, flags);
    log_savegame("written", path, g_last_written);
    return result;
}

/* ---- patch interface -------------------------------------------------------------------------------------------------- */

static void module_range(HMODULE module, const uint8_t **begin, const uint8_t **end, const uint8_t **code_begin,
                         const uint8_t **code_end)
{
    const uint8_t *base = (const uint8_t *)module;
    const IMAGE_NT_HEADERS32 *nt = (const IMAGE_NT_HEADERS32 *)(base + ((const IMAGE_DOS_HEADER *)base)->e_lfanew);
    const IMAGE_SECTION_HEADER *section = IMAGE_FIRST_SECTION(nt);
    *begin = base;
    *end = base + nt->OptionalHeader.SizeOfImage;
    *code_begin = *code_end = NULL;
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; i++, section++)
        if (section->Characteristics & IMAGE_SCN_MEM_EXECUTE) {
            *code_begin = base + section->VirtualAddress;
            *code_end = *code_begin + section->Misc.VirtualSize;
            return;
        }
}

E1400_PATCH_EXPORT int __cdecl e1400_patch_apply(const E1400PatchApi *api, E1400Target target)
{
    const E1400TargetInfo *info = api->target(target);
    char *slash;
    if (target != E1400_TARGET_GAME || !info) return 1;
    g_api = api;
    g_write_zip = api->setting_int(api, "zip", 1);
    g_include_save = api->setting_int(api, "include_save", 1);
    g_keep = api->setting_int(api, "keep", 5);
    snprintf(g_build, sizeof(g_build), "%s", info->build_id ? info->build_id : "unknown");
    snprintf(g_game_dir, sizeof(g_game_dir), "%s", info->path);
    if ((slash = strrchr(g_game_dir, '\\')) != NULL) *slash = 0;
    snprintf(g_loader_dir, sizeof(g_loader_dir), "%s\\e1400patch", g_game_dir);
    module_range((HMODULE)info->base, &g_exe_begin, &g_exe_end, &g_code_begin, &g_code_end);
    g_main_thread = GetCurrentThreadId();
    InitializeCriticalSection(&g_lock);
    if (api->hook(api, target, "ls_LoadSavegame", (void *)load_savegame, (void **)&g_load_savegame) ||
        api->hook(api, target, "ls_SaveGame", (void *)save_game, (void **)&g_save_game))
        return 1;
    g_handler = AddVectoredExceptionHandler(1, on_exception);
    g_previous_filter = SetUnhandledExceptionFilter(on_unhandled);
    api->log(api, "crash reports %s (e1400patch\\crashes, newest %d kept, save games %s)", g_write_zip ? "on" : "off",
             g_keep, g_include_save ? "included" : "not included");
    return 0;
}

E1400_PATCH_EXPORT void __cdecl e1400_patch_release(const E1400PatchApi *api, E1400Target target)
{
    (void)api;
    (void)target;
    if (g_handler) RemoveVectoredExceptionHandler(g_handler);
    g_handler = NULL;
    SetUnhandledExceptionFilter(g_previous_filter);
}
