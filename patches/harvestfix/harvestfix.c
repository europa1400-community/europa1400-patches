/* Harvest fix (harvestfix) for the game executable.
 *
 * Own code only (docs/legal.md). What the original does wrong, as observed behaviour:
 *
 * Characters get their work as actions: records in a fixed action table that the game updates every tick through a handler
 * per action kind. Each action stores the index of its character (16 bits at offset 8; the character table has 768 entries,
 * 0xffff means "no character"). Actions can outlive their character: in the reported saves a harvest action (he_UpdateErnten)
 * keeps running with index 0xffff. When it moves on to the next field, the handler uses that index without a check, reads
 * far behind the character table and the game crashes (access violation, "harvest crash"). The crash comes again after every
 * load of such a save, typically minutes to hours of game time later.
 *
 * What this patch changes: before the harvest handler runs, it checks the action's character index. An index outside the
 * character table ends the action with the game's own he_FreeAction, as the game does with finished actions; nothing else
 * changes. Valid actions run the original handler untouched. Where actions lose their character is not known yet; this
 * patch only removes the crash.
 *
 * The game updates actions on its main thread only; no locking is needed. */
#include <windows.h>
#include <stdint.h>

#include "e1400patch/patch_api.h"

#define CHARACTER_INDEX_OFFSET 8
#define CHARACTER_COUNT 768
#define LOGGED_MAX 20

typedef void(__cdecl *ActionFn)(void *action);

static const E1400PatchApi *g_api;
static ActionFn g_update_harvest, g_free_action;
static unsigned g_freed;

static void __cdecl update_harvest(void *action)
{
    uint16_t character = *(const uint16_t *)((const uint8_t *)action + CHARACTER_INDEX_OFFSET);
    if (character >= CHARACTER_COUNT) {
        if (++g_freed <= LOGGED_MAX)
            g_api->log(g_api, "harvest action %p has no character (index 0x%04x): ended instead of crashing (%u so far)",
                       action, character, g_freed);
        g_free_action(action);
        return;
    }
    g_update_harvest(action);
}

E1400_PATCH_EXPORT int __cdecl e1400_patch_apply(const E1400PatchApi *api, E1400Target target)
{
    if (target != E1400_TARGET_GAME) return 1;
    g_api = api;
    g_free_action = (ActionFn)api->symbol(target, "he_FreeAction");
    if (!g_free_action) return 1;
    return api->hook(api, target, "he_UpdateErnten", (void *)update_harvest, (void **)&g_update_harvest) ? 1 : 0;
}

E1400_PATCH_EXPORT void __cdecl e1400_patch_release(const E1400PatchApi *api, E1400Target target)
{
    (void)target;
    if (g_freed > LOGGED_MAX) api->log(api, "%u harvest actions without character ended in total", g_freed);
}
