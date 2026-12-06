/* e1400patch.dll - the loader runtime shared by all shims.
 *
 * The server shim or the game launch bridge calls e1400_attach() once its target module is loaded. On the first attach the
 * loader reads its configuration, the build tables and the manifests of patches/ and mods/, and loads the enabled patch
 * modules. Each attach identifies the target build (SHA-256 of the file) and applies every compatible patch for that
 * target. Hooks are created through MinHook (functions) or by writing IAT slots (imports); they are owned per patch and
 * target: a failing patch loses all its hooks, and e1400_detach() removes the hooks of a target before it is unloaded. */
#include "e1400core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "MinHook.h"
#include "memory.h"
#include "trampoline.h"
#include "buffer.h"
#include "hde/hde32.h"

enum { MAX_HOOKS = 512 };
enum { CHANGE_FUNCTION, CHANGE_IMPORT, CHANGE_EDIT };

typedef struct Patch {
    E1400Manifest manifest;
    HMODULE module;
    E1400PatchApplyFn apply;
    E1400PatchReleaseFn release;
    E1400PatchApi api;
    unsigned applied; /* bit per target */
} Patch;

typedef struct Hook {
    Patch *owner;     /* NULL: free entry */
    E1400Target target;
    int kind;
    void *address;
    void *detour;
    void *range;
    size_t size;
    DWORD protections[2];
    uint8_t saved[32];
    uint8_t installed[32];
    uint8_t replacement[16];
    int enabled;
} Hook;

typedef struct Target {
    E1400TargetInfo info;
    HMODULE module;
    char path[E1400_PATH];
    const E1400Build *build;
    E1400Image image;
} Target;

static CRITICAL_SECTION g_lock;
static int g_initialized;
static E1400Paths g_paths;
static E1400BuildSet g_builds;
static Patch g_patches[E1400_MAX_PATCHES];
static unsigned g_patch_count;
static Target g_targets[E1400_TARGET_COUNT];
static Hook g_hooks[MAX_HOOKS];
static unsigned g_hook_count;
static Patch *g_applying;
static const E1400Build *g_apply_symbols;
static E1400Target g_apply_target;
static DWORD g_apply_thread;
static E1400Result g_apply_error;
static E1400Result g_change_error;

/* ---- API for patches -------------------------------------------------------------------------------------------------- */

static Patch *patch_of(const E1400PatchApi *api)
{
    return (Patch *)((uint8_t *)api - offsetof(Patch, api));
}

static void api_log(const E1400PatchApi *self, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    e1400_log_v(self->patch_id, format, args);
    va_end(args);
}

static const char *api_setting(const E1400PatchApi *self, const char *key, const char *fallback)
{
    /* returned strings live in a small per-thread ring (valid for the next seven calls) */
    static __declspec(thread) char ring[8][256];
    static __declspec(thread) unsigned next;
    char *out = ring[next++ % 8], user[256];
    Patch *patch = patch_of(self);
    e1400_ini_get(patch->manifest.file, "settings", key, fallback ? fallback : "", out, sizeof(ring[0]));
    e1400_ini_get(g_paths.config, patch->manifest.id, key, "\x01", user, sizeof(user));
    if (user[0] != '\x01') snprintf(out, sizeof(ring[0]), "%s", user);
    return out;
}

static int api_setting_int(const E1400PatchApi *self, const char *key, int fallback)
{
    char text[32], *end;
    const char *value;
    long number;
    snprintf(text, sizeof(text), "%d", fallback);
    value = api_setting(self, key, text);
    number = strtol(value, &end, 0);
    return end == value ? fallback : (int)number;
}

static const E1400TargetInfo *api_target(E1400Target target)
{
    if ((unsigned)target >= E1400_TARGET_COUNT || !g_targets[target].module) return NULL;
    return &g_targets[target].info;
}

static const char *__cdecl api_result_string(E1400Result result)
{
    switch (result) {
    case E1400_OK: return "success";
    case E1400_ERROR_ARGUMENT: return "invalid argument";
    case E1400_ERROR_PHASE: return "mutation outside current apply callback";
    case E1400_ERROR_TARGET: return "target unavailable or not current target";
    case E1400_ERROR_SYMBOL: return "symbol unavailable or undeclared";
    case E1400_ERROR_RANGE: return "invalid or unsupported memory range";
    case E1400_ERROR_SIGNATURE: return "original memory signature mismatch";
    case E1400_ERROR_CONFLICT: return "memory range owned by another change";
    case E1400_ERROR_CAPACITY: return "change capacity exhausted";
    case E1400_ERROR_PROTECTION: return "page protection operation failed";
    case E1400_ERROR_WRITE: return "memory write failed";
    case E1400_ERROR_CACHE: return "instruction cache flush failed";
    case E1400_ERROR_HOOK: return "function hook operation failed";
    default: return "unknown result";
    }
}

static E1400Result reject_change(E1400Result result)
{
    if (g_applying && GetCurrentThreadId() == g_apply_thread) {
        g_change_error = result;
        e1400_log("%s: %s (%ld)", g_applying->manifest.id, api_result_string(result), (long)result);
        /* v1 keeps its historical ability to probe an optional hook. */
        if (g_applying->manifest.api >= 2 && !g_apply_error) g_apply_error = result;
    }
    return result;
}

static E1400Result mutation_allowed(const E1400PatchApi *api, E1400Target target)
{
    if (!g_applying || GetCurrentThreadId() != g_apply_thread || api != &g_applying->api)
        return E1400_ERROR_PHASE;
    if (target != g_apply_target || (unsigned)target >= E1400_TARGET_COUNT || !g_targets[target].module)
        return E1400_ERROR_TARGET;
    return E1400_OK;
}

static int target_contains(E1400Target target, const void *address, size_t size)
{
    uintptr_t base, offset;
    if ((unsigned)target >= E1400_TARGET_COUNT || !address || !size) return 0;
    base = (uintptr_t)g_targets[target].module;
    if (!base || (uintptr_t)address < base) return 0;
    offset = (uintptr_t)address - base;
    return offset < g_targets[target].image.image_size && size <= g_targets[target].image.image_size - offset;
}

static int overlaps(const void *a, size_t an, const void *b, size_t bn)
{
    uintptr_t av = (uintptr_t)a, bv = (uintptr_t)b;
    return av <= bv ? bv - av < an : av - bv < bn;
}

static int range_conflict(const void *address, size_t size)
{
    for (unsigned i = 0; i < g_hook_count; i++) {
        Hook *hook = &g_hooks[i];
        if (hook->owner && overlaps(address, size, hook->range, hook->size)) {
            e1400_log("%s: range %p + %lu conflicts with %s at %p + %lu", g_applying->manifest.id,
                address, (unsigned long)size, hook->owner->manifest.id, hook->range, (unsigned long)hook->size);
            return 1;
        }
    }
    return 0;
}

static int verify_symbol(E1400Target target, const E1400Symbol *symbol)
{
    Target *slot = &g_targets[target];
    uint8_t bytes[E1400_SIGNATURE_BYTES];
    const void *address = (uint8_t *)slot->module + symbol->rva;
    if (!target_contains(target, address, sizeof(bytes)) ||
        !e1400_image_at(&slot->image, symbol->rva, sizeof(bytes)) ||
        !e1400_memory_read(address, bytes, sizeof(bytes))) return 0;
    /* Account for verified loader-owned changes outside a new reservation. This
     * lets independent edits share a symbol's verification window without
     * mistaking a known change for external tampering. */
    for (unsigned i = 0; i < g_hook_count; i++) {
        Hook *change = &g_hooks[i];
        if (!change->owner || change->target != target || !change->enabled) continue;
        for (unsigned b = 0; b < sizeof(bytes); b++) {
            uintptr_t position = (uintptr_t)address + b;
            if (position >= (uintptr_t)change->range && position - (uintptr_t)change->range < change->size) {
                size_t offset = position - (uintptr_t)change->range;
                if (bytes[b] != change->installed[offset]) return 0;
                bytes[b] = change->saved[offset];
            }
        }
    }
    for (unsigned i = 0; i < sizeof(bytes); i++) {
        uint32_t rva = symbol->rva + i;
        if (slot->image.relocated && (slot->image.relocated[rva >> 3] & (1u << (rva & 7)))) {
            uint32_t start = rva, value;
            const uint8_t *file;
            unsigned back;
            /* A masked signature must not hide an unexpected pointer change.
             * Check the original HIGHLOW value plus the actual load delta first,
             * including relocations partially outside this signature window. */
            for (back = 0; back < 4; back++) {
                if (slot->image.relocation_starts[start >> 3] & (1u << (start & 7))) break;
                if (!start) return 0;
                start--;
            }
            if (back == 4 || !(file = e1400_image_at(&slot->image, start, 4))) return 0;
            memcpy(&value, file, sizeof(value));
            value += (uint32_t)((uintptr_t)slot->module - slot->image.image_base);
            if (bytes[i] != ((const uint8_t *)&value)[rva - start]) return 0;
            bytes[i] = 0;
        }
    }
    return e1400_fnv1a(bytes, sizeof(bytes)) == symbol->signature;
}

static void *api_symbol(E1400Target target, const char *name)
{
    const E1400Symbol *symbol;
    if ((unsigned)target >= E1400_TARGET_COUNT || !g_targets[target].module || !name) return NULL;
    symbol = e1400_build_symbol(g_targets[target].build, name);
    return symbol && verify_symbol(target, symbol) ? (uint8_t *)g_targets[target].module + symbol->rva : NULL;
}

static void *__cdecl api_patch_symbol(const E1400PatchApi *self, E1400Target target, const char *name)
{
    const E1400Symbol *symbol;
    if (!name || mutation_allowed(self, target)) return NULL;
    symbol = e1400_manifest_symbol(g_targets[target].build, g_apply_symbols, name);
    return symbol && verify_symbol(target, symbol) ? (uint8_t *)g_targets[target].module + symbol->rva : NULL;
}

static Hook *hook_add(Patch *owner, E1400Target target, int kind, void *address, void *range, size_t size)
{
    Hook *hook = NULL;
    if (!target_contains(target, range, size) || size > sizeof(g_hooks[0].saved)) {
        reject_change(E1400_ERROR_RANGE); return NULL;
    }
    if (range_conflict(range, size)) { reject_change(E1400_ERROR_CONFLICT); return NULL; }
    for (unsigned i = 0; i < g_hook_count; i++)
        if (!g_hooks[i].owner) { hook = &g_hooks[i]; break; }
    if (!hook) {
        if (g_hook_count == MAX_HOOKS) { reject_change(E1400_ERROR_CAPACITY); return NULL; }
        hook = &g_hooks[g_hook_count++];
    }
    memset(hook, 0, sizeof(*hook));
    if (!e1400_memory_protections(range, size, hook->protections) || !e1400_memory_read(range, hook->saved, size)) { reject_change(E1400_ERROR_RANGE); return NULL; }
    hook->owner = owner;
    hook->target = target;
    hook->kind = kind;
    hook->address = address;
    hook->range = range;
    hook->size = size;
    return hook;
}

static E1400Target target_of_address(const void *address)
{
    for (unsigned t = 0; t < E1400_TARGET_COUNT; t++)
        if (target_contains((E1400Target)t, address, 1)) return (E1400Target)t;
    return E1400_TARGET_COUNT;
}

static int api_hook_address(const E1400PatchApi *self, void *address, void *detour, void **original)
{
    E1400Target target = target_of_address(address);
    E1400Result result = mutation_allowed(self, target);
    Hook *hook;
    TRAMPOLINE plan = {0};
    uint8_t scratch[MEMORY_SLOT_SIZE], readable[32];
    size_t end, above;
    hde32s instruction;
    if (result) return reject_change(result);
    if (!detour) return reject_change(E1400_ERROR_ARGUMENT);
    /* Check the entry before decoding bytes that an earlier mod may have changed. */
    if (range_conflict(address, sizeof(JMP_REL))) return reject_change(E1400_ERROR_CONFLICT);
    if (!target_contains(target, address, sizeof(readable)) || !e1400_memory_read(address, readable, sizeof(readable)))
        return reject_change(E1400_ERROR_RANGE);
    /* Use the pinned MinHook trampoline planner to reserve displaced instructions
     * and its optional hot-patch area. Scratch code is never executed. */
    plan.pTarget = address;
    plan.pDetour = detour;
    plan.pTrampoline = scratch;
    if (!CreateTrampolineFunction(&plan) || !plan.nIP) return reject_change(E1400_ERROR_HOOK);
    end = plan.oldIPs[plan.nIP - 1];
    if (end < sizeof(JMP_REL)) {
        hde32_disasm((uint8_t *)address + end, &instruction);
        end += instruction.len;
    }
    above = plan.patchAbove ? sizeof(JMP_REL) : 0;
    if (end < (plan.patchAbove ? sizeof(JMP_REL_SHORT) : sizeof(JMP_REL)))
        end = plan.patchAbove ? sizeof(JMP_REL_SHORT) : sizeof(JMP_REL);
    if ((uintptr_t)address < above) return reject_change(E1400_ERROR_RANGE);
    hook = hook_add(g_applying, target, CHANGE_FUNCTION, address, (uint8_t *)address - above, end + above);
    if (!hook) return -1;
    hook->detour = detour;
    if (MH_CreateHook(address, detour, original) != MH_OK) {
        hook->owner = NULL;
        return reject_change(E1400_ERROR_HOOK);
    }
    return 0;
}

static int api_hook(const E1400PatchApi *self, E1400Target target, const char *name, void *detour, void **original)
{
    E1400Result result = mutation_allowed(self, target);
    void *address;
    if (result) return reject_change(result);
    address = api_patch_symbol(self, target, name);
    if (!address) return reject_change(E1400_ERROR_SYMBOL);
    return api_hook_address(self, address, detour, original);
}

static int api_hook_import(const E1400PatchApi *self, E1400Target target, const char *dll, const char *function, void *detour,
                           void **original)
{
    E1400Result result = mutation_allowed(self, target);
    void **slot;
    Hook *hook;
    if (result) return reject_change(result);
    if (!dll || !function || !detour) return reject_change(E1400_ERROR_ARGUMENT);
    if (!(slot = e1400_iat_slot(g_targets[target].module, dll, function))) return reject_change(E1400_ERROR_SYMBOL);
    hook = hook_add(g_applying, target, CHANGE_IMPORT, slot, slot, sizeof(*slot));
    if (!hook) return -1;
    memcpy(hook->replacement, &detour, sizeof(detour));
    if (original) memcpy(original, hook->saved, sizeof(*original));
    return 0;
}

static int import_range(Target *slot, const void *address, size_t size)
{
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)slot->image.data;
    const IMAGE_NT_HEADERS32 *nt = (const IMAGE_NT_HEADERS32 *)(slot->image.data + dos->e_lfanew);
    IMAGE_DATA_DIRECTORY directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IAT];
    uint32_t rva;
    if (directory.Size && overlaps(address, size, (uint8_t *)slot->module + directory.VirtualAddress, directory.Size)) return 1;
    /* Older PE files can omit the IAT directory. Walk the import descriptors too,
     * deriving slot counts from file thunks rather than resolved live pointers. */
    directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    rva = directory.VirtualAddress;
    if (!rva) return 0;
    for (unsigned d = 0; d < slot->image.image_size / sizeof(IMAGE_IMPORT_DESCRIPTOR); d++) {
        IMAGE_IMPORT_DESCRIPTOR import;
        const uint8_t *bytes = e1400_image_at(&slot->image, rva, sizeof(import));
        uint32_t name;
        if (!bytes) return 1; /* malformed imports: do not permit raw edits */
        memcpy(&import, bytes, sizeof(import));
        if (!import.Name) return 0;
        name = import.OriginalFirstThunk ? import.OriginalFirstThunk : import.FirstThunk;
        for (uint32_t i = 0; i < slot->image.image_size / 4; i++) {
            uint32_t thunk;
            uint64_t source = (uint64_t)name + i * 4, destination = (uint64_t)import.FirstThunk + i * 4;
            if (source > UINT32_MAX || destination > slot->image.image_size - 4) return 1;
            bytes = e1400_image_at(&slot->image, (uint32_t)source, 4);
            if (!bytes) return 1;
            memcpy(&thunk, bytes, sizeof(thunk));
            if (!thunk) break;
            if (overlaps(address, size, (uint8_t *)slot->module + (uint32_t)destination, 4)) return 1;
        }
        if (rva > UINT32_MAX - sizeof(import)) return 1;
        rva += sizeof(import);
    }
    return 1;
}

static E1400Result __cdecl api_edit_memory(const E1400PatchApi *self, const E1400MemoryEdit *edit)
{
    E1400Result result;
    Target *slot;
    const E1400Symbol *symbol;
    Hook *change;
    void *address;
    uint32_t rva;
    if (!edit || edit->struct_size < sizeof(*edit) || !edit->symbol || !edit->replacement || edit->flags)
        return reject_change(E1400_ERROR_ARGUMENT);
    result = mutation_allowed(self, (E1400Target)edit->target);
    if (result) return reject_change(result);
    if (g_applying->manifest.api < 2) return reject_change(E1400_ERROR_ARGUMENT);
    if (!edit->length || edit->offset >= E1400_SIGNATURE_BYTES || edit->length > E1400_SIGNATURE_BYTES - edit->offset)
        return reject_change(E1400_ERROR_RANGE);
    slot = &g_targets[edit->target];
    if (!e1400_list_contains(g_applying->manifest.symbols[edit->target], edit->symbol))
        return reject_change(E1400_ERROR_SYMBOL);
    symbol = e1400_manifest_symbol(slot->build, g_apply_symbols, edit->symbol);
    if (!symbol) return reject_change(E1400_ERROR_SYMBOL);
    if (symbol->rva > UINT32_MAX - edit->offset) return reject_change(E1400_ERROR_RANGE);
    rva = symbol->rva + edit->offset;
    address = (uint8_t *)slot->module + rva;
    if (!target_contains((E1400Target)edit->target, address, edit->length) ||
        !e1400_image_at(&slot->image, rva, edit->length)) return reject_change(E1400_ERROR_RANGE);
    if (range_conflict(address, edit->length)) return reject_change(E1400_ERROR_CONFLICT);
    for (uint32_t i = rva; i < rva + edit->length; i++)
        if (slot->image.relocated && (slot->image.relocated[i >> 3] & (1u << (i & 7))))
            return reject_change(E1400_ERROR_RANGE);
    if (import_range(slot, address, edit->length)) return reject_change(E1400_ERROR_RANGE);
    if (!verify_symbol((E1400Target)edit->target, symbol)) return reject_change(E1400_ERROR_SIGNATURE);
    change = hook_add(g_applying, (E1400Target)edit->target, CHANGE_EDIT, address, address, edit->length);
    if (!change) return g_change_error;
    if (e1400_fnv1a(change->saved, change->size) != edit->expected_hash) {
        change->owner = NULL;
        return reject_change(E1400_ERROR_SIGNATURE);
    }
    if (!e1400_memory_read(edit->replacement, change->replacement, edit->length)) {
        change->owner = NULL;
        return reject_change(E1400_ERROR_ARGUMENT);
    }
    return E1400_OK;
}

/* ---- transactional activation and ownership --------------------------------------------------------------------------- */

static E1400Result changes_enable(Patch *owner, E1400Target target)
{
    uint8_t live[32];
    /* Revalidate every reservation before the first mutation. */
    for (unsigned i = 0; i < g_hook_count; i++) {
        Hook *hook = &g_hooks[i];
        if (hook->owner != owner || hook->target != target) continue;
        if (!e1400_memory_read(hook->range, live, hook->size) || memcmp(live, hook->saved, hook->size))
            return E1400_ERROR_SIGNATURE;
    }
    for (unsigned i = 0; i < g_hook_count; i++) {
        Hook *hook = &g_hooks[i];
        E1400Result result;
        if (hook->owner != owner || hook->target != target) continue;
        if (hook->kind == CHANGE_FUNCTION) {
            if (e1400_test_should_fail(5) || MH_EnableHook(hook->address) != MH_OK) return E1400_ERROR_HOOK;
            hook->enabled = 1;
            result = e1400_memory_restore_protections(hook->range, hook->size, hook->protections);
            if (result) return result;
            result = e1400_memory_flush(hook->range, hook->size);
            if (result) return result;
        } else {
            /* A failed write may have changed some bytes: rollback must include it. */
            hook->enabled = 1;
            result = e1400_memory_write(hook->address, hook->replacement, hook->size);
            if (result) return result;
        }
        if (!e1400_memory_read(hook->range, hook->installed, hook->size)) return E1400_ERROR_RANGE;
    }
    return E1400_OK;
}

static void hooks_remove(Patch *owner, E1400Target target)
{
    for (unsigned i = g_hook_count; i > 0; i--) {
        Hook *hook = &g_hooks[i - 1];
        if (!hook->owner || hook->target != target || (owner && hook->owner != owner)) continue;
        if (hook->kind == CHANGE_FUNCTION) {
            if (MH_RemoveHook(hook->address) != MH_OK) e1400_changes_fatal("function hook");
            e1400_memory_restore_protections(hook->range, hook->size, hook->protections);
            if (hook->enabled && e1400_memory_flush(hook->range, hook->size)) e1400_changes_fatal("hook cache flush");
        } else if (hook->enabled) {
            if (e1400_memory_write(hook->address, hook->saved, hook->size)) e1400_changes_fatal("memory edit or import");
        }
        hook->owner = NULL;
    }
    while (g_hook_count && !g_hooks[g_hook_count - 1].owner) g_hook_count--;
}

/* ---- initialization --------------------------------------------------------------------------------------------------- */

static Patch *patch_by_id(const char *id)
{
    for (unsigned i = 0; i < g_patch_count; i++)
        if (!_stricmp(g_patches[i].manifest.id, id)) return &g_patches[i];
    return NULL;
}

static void collect(const char *dir, const char *kind)
{
    E1400Manifest found[E1400_MAX_PATCHES];
    unsigned count = e1400_manifests_scan(found, E1400_MAX_PATCHES, dir);
    for (unsigned i = 0; i < count && g_patch_count < E1400_MAX_PATCHES; i++) {
        E1400Manifest *manifest = &found[i];
        if (_stricmp(manifest->kind, kind)) {
            e1400_log("skip %s: kind %s in %s", manifest->id, manifest->kind, dir);
            continue;
        }
        if (patch_by_id(manifest->id)) {
            e1400_log("skip %s in %s: id already used", manifest->id, dir);
            continue;
        }
        if (!e1400_manifest_enabled(manifest, g_paths.config)) {
            e1400_log("%s %s %s: disabled", kind, manifest->id, manifest->version);
            continue;
        }
        if (manifest->api == 0 || manifest->api > E1400_PATCH_API_VERSION) {
            e1400_log("skip %s: needs patch API %u, loader provides %u", manifest->id, manifest->api, E1400_PATCH_API_VERSION);
            continue;
        }
        g_patches[g_patch_count++].manifest = *manifest;
    }
}

/* Drops patches whose requirements are missing or that conflict with an earlier one (repeated until stable). */
static void resolve_dependencies(void)
{
    int changed = 1;
    while (changed) {
        changed = 0;
        for (unsigned i = 0; i < g_patch_count; i++) {
            E1400Manifest *manifest = &g_patches[i].manifest;
            const char *problem = NULL;
            char item[E1400_NAME] = "";
            for (const char *p = manifest->requires; *p && !problem;) {
                size_t length;
                while (*p == ',' || *p == ' ') p++;
                if (!(length = strcspn(p, ", "))) break;
                snprintf(item, sizeof(item), "%.*s", (int)length, p);
                if (!patch_by_id(item)) problem = "requires";
                p += length;
            }
            for (unsigned j = 0; j < i && !problem; j++)
                if (e1400_list_contains(manifest->conflicts, g_patches[j].manifest.id) ||
                    e1400_list_contains(g_patches[j].manifest.conflicts, manifest->id)) {
                    problem = "conflicts with";
                    snprintf(item, sizeof(item), "%s", g_patches[j].manifest.id);
                }
            if (problem) {
                e1400_log("skip %s: %s %s", manifest->id, problem, item);
                memmove(&g_patches[i], &g_patches[i + 1], (g_patch_count - i - 1) * sizeof(Patch));
                g_patch_count--;
                changed = 1;
                break;
            }
        }
    }
}

static void load_modules(void)
{
    for (unsigned i = 0; i < g_patch_count;) {
        Patch *patch = &g_patches[i];
        char path[E1400_PATH];
        e1400_path_join(path, sizeof(path), patch->manifest.dir, patch->manifest.module);
        patch->module = LoadLibraryExA(path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
        patch->apply = patch->module ? (E1400PatchApplyFn)GetProcAddress(patch->module, E1400_PATCH_APPLY_EXPORT) : NULL;
        patch->release = patch->module ? (E1400PatchReleaseFn)GetProcAddress(patch->module, E1400_PATCH_RELEASE_EXPORT) : NULL;
        if (!patch->apply) {
            e1400_log("skip %s: cannot load %s (error %lu)", patch->manifest.id, path, GetLastError());
            if (patch->module) FreeLibrary(patch->module);
            memmove(patch, patch + 1, (g_patch_count - i - 1) * sizeof(Patch));
            g_patch_count--;
            continue;
        }
        i++;
    }
    /* the API structs point into g_patches, which no longer moves */
    for (unsigned i = 0; i < g_patch_count; i++) {
        Patch *patch = &g_patches[i];
        patch->api = (E1400PatchApi){E1400_PATCH_API_VERSION, sizeof(E1400PatchApi), patch->manifest.id, patch->manifest.dir,
                                     api_log, api_setting, api_setting_int, api_target, api_symbol, api_hook,
                                     api_hook_address, api_hook_import, api_edit_memory, api_result_string, api_patch_symbol};
        e1400_log("%s %s %s loaded (%s)", patch->manifest.kind, patch->manifest.id, patch->manifest.version, patch->manifest.dir);
    }
}

static int initialize(void)
{
    char loader_dir[E1400_PATH];
    HMODULE self = NULL;
    MH_STATUS status;
    if (g_initialized) return 0;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)initialize,
                       &self);
    e1400_module_dir(self, loader_dir, sizeof(loader_dir));
    e1400_paths_init(&g_paths, loader_dir);
    e1400_log_open(g_paths.log);
    e1400_log("e1400patch %s (patch API %u), game %s", E1400PATCH_VERSION, E1400_PATCH_API_VERSION, g_paths.game);
    if ((status = MH_Initialize()) != MH_OK && status != MH_ERROR_ALREADY_INITIALIZED) {
        e1400_log("MinHook: %s", MH_StatusToString(status));
        return -1;
    }
    e1400_builds_load(&g_builds, g_paths.builds);
    e1400_log("%u build table(s) in %s", g_builds.count, g_paths.builds);
    collect(g_paths.patches, "patch");
    collect(g_paths.mods, "mod");
    resolve_dependencies();
    load_modules();
    g_initialized = 1;
    return 0;
}

/* Dependencies must have applied, not merely have a DLL on disk. Same-target
 * requirements wait regardless of numeric order; requirements on another target
 * must already be active (e.g. game before server). */
static int dependencies_ready(Patch *patch, E1400Target target, const unsigned char *done)
{
    for (const char *p = patch->manifest.requires; *p;) {
        char id[E1400_NAME];
        size_t length;
        Patch *required;
        while (*p == ',' || *p == ' ') p++;
        length = strcspn(p, ", ");
        if (!length) break;
        snprintf(id, sizeof(id), "%.*s", (int)length, p);
        p += length;
        required = patch_by_id(id);
        if (!required) return -1;
        if (required->manifest.targets & (1u << target)) {
            if (!done[required - g_patches]) return 0;
            if (!(required->applied & (1u << target))) return -1;
        } else if (!required->applied) return -1;
    }
    return 1;
}

/* ---- shim interface --------------------------------------------------------------------------------------------------- */

__declspec(dllexport) int __cdecl e1400_attach(E1400Target target, HMODULE module, const char *path)
{
    Target *slot;
    char sha256[65];
    unsigned applied = 0;
    unsigned char done[E1400_MAX_PATCHES] = {0};
    if ((unsigned)target >= E1400_TARGET_COUNT || !module) return -1;
    EnterCriticalSection(&g_lock);
    if (g_applying) { LeaveCriticalSection(&g_lock); return -1; }
    if (initialize()) {
        LeaveCriticalSection(&g_lock);
        return -1;
    }
    slot = &g_targets[target];
    if (slot->module == module) { /* attached again (game hosts once more): hooks are still in place */
        LeaveCriticalSection(&g_lock);
        return 0;
    }
    if (slot->module) {
        LeaveCriticalSection(&g_lock);
        return -1; /* the previous target must be explicitly detached first */
    }
    memset(slot, 0, sizeof(*slot));
    if (e1400_image_load(path, &slot->image)) {
        LeaveCriticalSection(&g_lock);
        return -1;
    }
    slot->module = module;
    snprintf(slot->path, sizeof(slot->path), "%s", path);
    if (e1400_sha256_file(path, sha256)) sha256[0] = 0;
    slot->build = e1400_builds_find(&g_builds, e1400_target_name(target), sha256);
    slot->info = (E1400TargetInfo){e1400_target_name(target), module, slot->path, slot->build ? slot->build->id : NULL};
    e1400_log("attach %s: %s, sha256 %s, build %s", e1400_target_name(target), path, sha256[0] ? sha256 : "?",
              slot->build ? slot->build->id : "unknown");
    for (unsigned pass = 0; pass < g_patch_count; pass++) {
        int progress = 0;
        for (unsigned i = 0; i < g_patch_count; i++) {
            Patch *patch = &g_patches[i];
            E1400Build local;
            char why[256];
            int result, ready;
            if (done[i]) continue;
            if (!(patch->manifest.targets & (1u << target))) { done[i] = 1; continue; }
            ready = dependencies_ready(patch, target, done);
            if (!ready) continue;
            done[i] = 1;
            progress = 1;
            if (ready < 0) {
                e1400_log("%s: not applied to %s: required patch did not apply", patch->manifest.id, e1400_target_name(target));
                continue;
            }
            if (e1400_manifest_check(&patch->manifest, target, slot->build, &local, why, sizeof(why))) {
                e1400_log("%s: not applied to %s: %s", patch->manifest.id, e1400_target_name(target), why);
                continue;
            }
            unsigned symbol_index;
            for (symbol_index = 0; symbol_index < local.symbol_count; symbol_index++) {
                if (!verify_symbol(target, &local.symbols[symbol_index])) {
                    e1400_log("%s: not applied to %s: invalid signature for patch-local symbol %s",
                              patch->manifest.id, e1400_target_name(target), local.symbols[symbol_index].name);
                    break;
                }
            }
            if (symbol_index < local.symbol_count) {
                free(local.symbols);
                continue;
            }
            g_applying = patch;
            g_apply_symbols = &local;
            g_apply_target = target;
            g_apply_thread = GetCurrentThreadId();
            g_apply_error = E1400_OK;
            result = patch->apply(&patch->api, target);
            if (!result && g_apply_error) result = g_apply_error;
            g_applying = NULL;
            g_apply_symbols = NULL;
            free(local.symbols);
            g_apply_thread = 0;
            if (result) {
                hooks_remove(patch, target);
                e1400_log("%s: apply to %s failed (%d), hooks removed; queued edits discarded", patch->manifest.id, e1400_target_name(target), result);
                continue;
            }
            result = changes_enable(patch, target);
            if (result) {
                hooks_remove(patch, target);
                e1400_log("%s: commit to %s failed: %s (%d), changes rolled back", patch->manifest.id,
                    e1400_target_name(target), api_result_string(result), result);
                continue;
            }
            patch->applied |= 1u << target;
            applied++;
            e1400_log("%s: applied to %s", patch->manifest.id, e1400_target_name(target));
        }
        if (!progress) break;
    }
    for (unsigned i = 0; i < g_patch_count; i++)
        if (!done[i] && (g_patches[i].manifest.targets & (1u << target)))
            e1400_log("%s: not applied to %s: unresolved or cyclic dependency", g_patches[i].manifest.id,
                e1400_target_name(target));
    e1400_log("%s: %u patch(es) applied", e1400_target_name(target), applied);
    LeaveCriticalSection(&g_lock);
    return 0;
}

__declspec(dllexport) void __cdecl e1400_detach(E1400Target target)
{
    if ((unsigned)target >= E1400_TARGET_COUNT) return;
    EnterCriticalSection(&g_lock);
    if (g_targets[target].module) {
        hooks_remove(NULL, target);
        for (unsigned i = 0; i < g_patch_count; i++) {
            Patch *patch = &g_patches[i];
            if (!(patch->applied & (1u << target))) continue;
            if (patch->release) patch->release(&patch->api, target);
            patch->applied &= ~(1u << target);
        }
        e1400_log("detach %s", e1400_target_name(target));
        e1400_image_free(&g_targets[target].image);
        memset(&g_targets[target], 0, sizeof(g_targets[target]));
    }
    LeaveCriticalSection(&g_lock);
}

__declspec(dllexport) int __cdecl e1400_original_server(char *out, size_t size)
{
    char loader_dir[E1400_PATH];
    E1400Paths paths;
    HMODULE self = NULL;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)e1400_original_server, &self);
    e1400_module_dir(self, loader_dir, sizeof(loader_dir));
    e1400_paths_init(&paths, loader_dir);
    return e1400_resolve_original_server(&paths, out, size);
}

/* Remote-thread entry point used by the x86 launcher, after LoadLibrary returned.
 * Keep the loader referenced for the process lifetime, including between hosted games. */
__declspec(dllexport) DWORD WINAPI e1400_start_game(LPVOID parameter)
{
    char path[E1400_PATH];
    DWORD length;
    (void)parameter;
    length = GetModuleFileNameA(NULL, path, sizeof(path));
    if (!length || length >= sizeof(path)) return 1;
    return e1400_attach(E1400_TARGET_GAME, GetModuleHandleA(NULL), path) ? 1 : 0;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(instance);
        InitializeCriticalSection(&g_lock);
    }
    return TRUE;
}
