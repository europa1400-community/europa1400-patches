/* e1400patch - public patch module API.
 *
 * A patch module is a DLL in <game>/patches/<id>/ (or <game>/mods/<id>/) next to its manifest patch.ini. The loader calls
 * e1400_patch_apply() once for every target the manifest lists, as soon as that target module is loaded and identified.
 * Everything a patch needs from the game goes through this API: addresses come from verified build tables (symbols), hooks
 * and memory edits are queued and owned by the loader (and rolled back if the patch fails or the target is unloaded).
 *
 * Compatibility: E1400_PATCH_API_VERSION grows with new functions appended to E1400PatchApi; struct_size tells a patch which
 * functions exist. Existing members never change meaning. */
#pragma once

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define E1400_PATCH_API_VERSION 3

/* Target modules a patch can change. Several targets per patch are allowed (e.g. a network fix touching server and game). */
typedef enum E1400Target {
    E1400_TARGET_SERVER = 0, /* server.dll (loaded by the hosting game only) */
    E1400_TARGET_GAME = 1,   /* the game executable (attached by e1400patch-launch.exe) */
    E1400_TARGET_COUNT
} E1400Target;

typedef struct E1400TargetInfo {
    const char *name;     /* "server", "game" */
    void *base;           /* loaded module base */
    const char *path;     /* file the module was loaded from */
    const char *build_id; /* identified build, e.g. "server-de-2.06"; NULL for an unknown build */
} E1400TargetInfo;

/* Stable API v2 result codes. Existing v1 hook functions still return zero on
 * success and nonzero on failure; callers must not depend on their exact code. */
typedef int32_t E1400Result;
enum {
    E1400_OK = 0,
    E1400_ERROR_ARGUMENT = -1,
    E1400_ERROR_PHASE = -2,
    E1400_ERROR_TARGET = -3,
    E1400_ERROR_SYMBOL = -4,
    E1400_ERROR_RANGE = -5,
    E1400_ERROR_SIGNATURE = -6,
    E1400_ERROR_CONFLICT = -7,
    E1400_ERROR_CAPACITY = -8,
    E1400_ERROR_PROTECTION = -9,
    E1400_ERROR_WRITE = -10,
    E1400_ERROR_CACHE = -11,
    E1400_ERROR_HOOK = -12
};

/* A queued edit of at most 16 bytes, wholly inside [symbol, symbol + 16).
 * expected_hash is FNV-1a of the exact original edit bytes (not relocation-masked).
 * Edits of relocation bytes and import slots are rejected: use hooks for those.
 * The loader copies replacement during the call; no caller buffer is retained.
 * Set struct_size to sizeof(E1400MemoryEdit), flags to zero. */
typedef struct E1400MemoryEdit {
    uint32_t struct_size;
    uint32_t target;        /* E1400Target */
    const char *symbol;     /* declared in the manifest's [symbols] for this target */
    uint32_t offset;
    uint32_t length;
    uint32_t expected_hash;
    const void *replacement;
    uint32_t flags;         /* reserved, must be zero */
} E1400MemoryEdit;

typedef struct E1400PatchApi E1400PatchApi;
struct E1400PatchApi {
    uint32_t api_version; /* E1400_PATCH_API_VERSION of the loader */
    uint32_t struct_size; /* sizeof(E1400PatchApi) of the loader */
    const char *patch_id; /* id of the patch this instance belongs to */
    const char *patch_dir;

    /* Writes a line to the loader log, prefixed with the patch id. */
    void (*log)(const E1400PatchApi *self, const char *format, ...);
    /* Patch setting: user override from e1400patch.ini [<patch id>], else [settings] of the manifest, else fallback. */
    const char *(*setting)(const E1400PatchApi *self, const char *key, const char *fallback);
    int (*setting_int)(const E1400PatchApi *self, const char *key, int fallback);

    /* The target module, NULL while it is not loaded. */
    const E1400TargetInfo *(*target)(E1400Target target);
    /* Address of a named symbol, checked against its live, relocation-masked 16-byte signature.
     * Known loader-owned changes are accounted for. NULL when unavailable or otherwise modified. */
    void *(*symbol)(E1400Target target, const char *name);
    /* Redirects a function (by symbol) to detour; *original receives a callable trampoline. The hook belongs to the patch. */
    int (*hook)(const E1400PatchApi *self, E1400Target target, const char *symbol, void *detour, void **original);
    /* Same for a raw address inside a target module (use only with addresses derived from verified symbols). */
    int (*hook_address)(const E1400PatchApi *self, void *address, void *detour, void **original);
    /* Redirects an import of a target module (its IAT slot), e.g. ("WS2_32.dll", "#16") or ("KERNEL32.dll", "Sleep"). */
    int (*hook_import)(const E1400PatchApi *self, E1400Target target, const char *dll, const char *function, void *detour,
                       void **original);

    /* API v2 (manifest api=2): only callable on the apply thread for its current target. Queues an
     * edit; it becomes visible only after apply succeeds and the loader commits
     * all changes. A rejected mutation poisons a v2 patch's whole transaction,
     * even if the patch ignores the returned error and returns zero. */
    E1400Result (__cdecl *edit_memory)(const E1400PatchApi *self, const E1400MemoryEdit *edit);
    /* Static English diagnostic string, valid for the lifetime of the runtime. */
    const char *(__cdecl *result_string)(E1400Result result);

    /* API v3: on the apply thread for its current target, resolve a verified
     * symbol from this patch's table first, then from the shared build table.
     * Save the returned address if it is needed after apply. */
    void *(__cdecl *patch_symbol)(const E1400PatchApi *self, E1400Target target, const char *name);
};

/* Size of the immutable v1 prefix: usable without requiring the newest SDK size. */
#define E1400_PATCH_API_V1_SIZE ((uint32_t)offsetof(E1400PatchApi, edit_memory))

/* Exported by every patch module (extern "C", __cdecl). Return 0 when the patch is applied to this target. A non-zero result
 * makes the loader discard every queued hook and edit for this target. Commit failures roll back changes too. */
typedef int(__cdecl *E1400PatchApplyFn)(const E1400PatchApi *api, E1400Target target);
#define E1400_PATCH_APPLY_EXPORT "e1400_patch_apply"

/* Optional: called before a target is unloaded (after the loader removed the patch's hooks for it). */
typedef void(__cdecl *E1400PatchReleaseFn)(const E1400PatchApi *api, E1400Target target);
#define E1400_PATCH_RELEASE_EXPORT "e1400_patch_release"

#define E1400_PATCH_EXPORT __declspec(dllexport)

#ifdef __cplusplus
}
#endif
