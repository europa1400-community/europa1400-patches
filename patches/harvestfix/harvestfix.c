/* Harvest fix (harvestfix) for the game executable.
 *
 * Own code only (docs/legal.md). What the original does wrong, as observed behaviour (case C001, README.md):
 *
 * - Leases (forests, fields, mines, pastures: buildings of category 2) go back to the town when their holder dies
 *   normally. Popes and emperors take part in lease auctions like rich citizens, but their scheduled end of office
 *   (amt_RetireExpiredRulers) removes them without that step: the lease keeps pointing to the freed person slot.
 * - The lease AI (ai_RunResourceMaster) issues work (harvesting, mining, animals, herbs, storing) in the name of the
 *   building's owner slot without checking it. For a freed slot that is "no issuer" (index 0xffff, id -1). In single
 *   player the action allocator accepts it; in multiplayer such requests are refused and the lease just stops working.
 * - Nothing cancels an action without issuer (the game's per-tick check he_CancelInvalidBuildingAction skips them). The
 *   handlers of harvesting, mining and animals read the issuer's person entry unchecked; harvesting crashes when it moves
 *   on to the next plant.
 *
 * What this patch changes:
 *
 * 1. he_CancelInvalidBuildingAction: after the game's own check, an action of the lease work kinds without issuer gets
 *    the state the game gives actions whose issuer died (-2); the handler, which runs right after, ends it the regular
 *    way (plants given back, action freed). Unlike the game, the due time is left as it is: all callers that meet such
 *    actions run the handler at once. Saves that already contain such actions stay playable.
 * 2. ai_RunResourceMaster (setting repair_leases): when the lease AI is about to work a building whose owner slot is
 *    empty, the lease is given back to the town instead (both owner fields, as a normal death does) and no work without
 *    issuer is created. Saves in which a ruler already died holding a lease are repaired as soon as the AI looks at it,
 *    unless a new person has taken the freed slot in the meantime (then the lease has silently passed to that person,
 *    which cannot be told apart from a regular owner).
 * 3. amt_RetireExpiredRulers (setting return_leases): before a ruler whose office ends is removed, the ruler's buildings
 *    are handed to the town with the game's own gm_TransferEntityBuildings, as a normal death without heir does. This
 *    removes the cause.
 *
 * Parts 2 and 3 send the commands the game sends in these situations, from routines that run on one PC only in
 * multiplayer (the lease AI is split between the players, the end of office runs where its action was created). All
 * players need the same patch version.
 *
 * Interface knowledge used: action +0x00 kind (u8), +0x08 issuer index (u16, 0xffff = none), +0x70 state (int; -1/-2 =
 * ending); master +0x16c building; building +0x01 id (int), +0x27 owner slot (u16); person table of 768 slots of 0x21c
 * bytes, slot +0x00 index (0xffff = free), +0x04 id; gm_CityEntity points to the town's person slot. */
#include <windows.h>
#include <stdint.h>

#include "e1400patch/patch_api.h"

#define ACTION_KIND 0x00
#define ACTION_ISSUER 0x08
#define ACTION_STATE 0x70
#define STATE_CANCELLED (-2)
#define MASTER_BUILDING 0x16c
#define BUILDING_ID 0x01
#define BUILDING_OWNER 0x27
#define PERSON_COUNT 768
#define PERSON_SIZE 0x21c
#define PERSON_ID 0x04
#define SLOT_FREE 0xffff
#define LOGGED_MAX 20
#define RECENT_MAX 32
#define RETRY_AFTER 200 /* lease AI runs (of all leases) until a repair that has not taken effect is sent again */

/* Kinds of work the master AI issues in the building owner's name (mining 0x03, production 0x04/0x08, storing 0x09,
   herbs 0x14, animals 0x15, harvesting 0x28, 0x8c). Their creators (master AI, player dialogs, the follow-up harvest)
   all pass the building owner's or the player's id, so they never run without issuer in a healthy game. */
static const unsigned char WORK_KINDS[] = {0x03, 0x04, 0x08, 0x09, 0x14, 0x15, 0x28, 0x8c};

typedef void(__cdecl *ActionFn)(void *action);
typedef int(__cdecl *MasterFn)(void *master);
typedef void(__cdecl *VoidFn)(void);
typedef void(__cdecl *KillFn)(int id, int mode);
typedef void(__cdecl *SetOwnerFn)(int building, int proprietor, int holder);
typedef void *(__cdecl *LookupFn)(int id);
typedef void(__cdecl *TransferFn)(void *from, void *to);

static const E1400PatchApi *g_api;
static ActionFn g_cancel_invalid;
static MasterFn g_run_lease_master;
static VoidFn g_retire_rulers;
static KillFn g_request_kill;
static SetOwnerFn g_set_owner;
static LookupFn g_lookup;
static TransferFn g_transfer;
static uint8_t **g_city;   /* gm_CityEntity: pointer to the town's person slot */
static uint8_t *g_persons; /* gm_EntitySlotTable */
static int g_in_retire;
static unsigned g_cancelled, g_repaired, g_returned;

/* Buildings whose lease was just given back: the command takes effect a little later, so it is not repeated at once. If
   it has not taken effect after RETRY_AFTER lease AI runs (lost command, the same save loaded again), it is sent again. */
typedef struct Recent {
    int used;
    int building;
    unsigned sent_at; /* value of g_runs when the command was sent */
} Recent;
static Recent g_recent[RECENT_MAX];
static unsigned g_runs;

static uint16_t u16_at(const void *base, unsigned offset) { return *(const uint16_t *)((const uint8_t *)base + offset); }
static int int_at(const void *base, unsigned offset) { return *(const int *)((const uint8_t *)base + offset); }

/* ---- part 1: cancel lease work without issuer ------------------------------------------------------------------------- */

static int work_kind(unsigned char kind)
{
    for (unsigned i = 0; i < sizeof(WORK_KINDS); i++)
        if (WORK_KINDS[i] == kind) return 1;
    return 0;
}

static void __cdecl cancel_invalid(void *action)
{
    int *state = (int *)((uint8_t *)action + ACTION_STATE);
    unsigned char kind = *((uint8_t *)action + ACTION_KIND);
    g_cancel_invalid(action);
    if (u16_at(action, ACTION_ISSUER) == SLOT_FREE && work_kind(kind) && *state != -1 && *state != STATE_CANCELLED) {
        *state = STATE_CANCELLED;
        if (++g_cancelled <= LOGGED_MAX)
            g_api->log(g_api, "action %p (kind 0x%02x) has no issuer: cancelled (%u so far)", action, kind, g_cancelled);
    }
}

/* ---- part 2: give leases with an empty owner slot back to the town ------------------------------------------------------ */

static Recent *recent_find(int building)
{
    for (int i = 0; i < RECENT_MAX; i++)
        if (g_recent[i].used && g_recent[i].building == building) return &g_recent[i];
    return NULL;
}

static void recent_add(int building)
{
    Recent *slot = &g_recent[0];
    for (int i = 0; i < RECENT_MAX; i++) {
        if (!g_recent[i].used) {
            slot = &g_recent[i];
            break;
        }
        if (g_runs - g_recent[i].sent_at > g_runs - slot->sent_at) slot = &g_recent[i]; /* oldest */
    }
    *slot = (Recent){1, building, g_runs};
}

static int __cdecl run_lease_master(void *master)
{
    const uint8_t *building = master ? *(const uint8_t *const *)((const uint8_t *)master + MASTER_BUILDING) : NULL;
    uint16_t owner;
    int building_id, town;
    Recent *recent;
    g_runs++;
    if (!building || !*g_city) return g_run_lease_master(master);
    owner = u16_at(building, BUILDING_OWNER);
    building_id = int_at(building, BUILDING_ID);
    recent = recent_find(building_id);
    if (owner >= PERSON_COUNT || u16_at(g_persons + owner * PERSON_SIZE, 0) != SLOT_FREE) {
        if (recent) recent->used = 0;
        return g_run_lease_master(master);
    }
    /* The owner slot is empty: work issued now would have no issuer. The AI run is skipped for this master. */
    if (!recent || g_runs - recent->sent_at >= RETRY_AFTER) {
        town = int_at(*g_city, PERSON_ID);
        g_set_owner(building_id, town, town);
        if (recent) recent->sent_at = g_runs;
        else recent_add(building_id);
        if (++g_repaired <= LOGGED_MAX)
            g_api->log(g_api, "building %d: owner slot %u is empty, lease given back to the town (%u so far)", building_id,
                       owner, g_repaired);
    }
    return 0;
}

/* ---- part 3: rulers give their buildings back before they are removed ------------------------------------------------- */

static void __cdecl request_kill(int id, int mode)
{
    void *ruler;
    if (g_in_retire && *g_city && (ruler = g_lookup(id)) != NULL && ruler != (void *)*g_city) {
        g_in_retire = 0; /* the transfer itself must not start another one */
        g_transfer(ruler, *g_city);
        g_in_retire = 1;
        if (++g_returned <= LOGGED_MAX)
            g_api->log(g_api, "ruler %d leaves office: buildings handed to the town first (%u so far)", id, g_returned);
    }
    g_request_kill(id, mode);
}

static void __cdecl retire_rulers(void)
{
    g_in_retire = 1;
    g_retire_rulers();
    g_in_retire = 0;
}

/* ---- patch interface -------------------------------------------------------------------------------------------------- */

E1400_PATCH_EXPORT int __cdecl e1400_patch_apply(const E1400PatchApi *api, E1400Target target)
{
    if (target != E1400_TARGET_GAME) return 1;
    g_api = api;
    g_city = (uint8_t **)api->symbol(target, "gm_CityEntity");
    g_persons = (uint8_t *)api->symbol(target, "gm_EntitySlotTable");
    g_set_owner = (SetOwnerFn)api->symbol(target, "cm_SendSetGebBesitzer");
    g_lookup = (LookupFn)api->symbol(target, "gm_LookupEntityRecordById");
    g_transfer = (TransferFn)api->symbol(target, "gm_TransferEntityBuildings");
    if (!g_city || !g_persons || !g_set_owner || !g_lookup || !g_transfer) return 1;
    if (api->hook(api, target, "he_CancelInvalidBuildingAction", (void *)cancel_invalid, (void **)&g_cancel_invalid))
        return 1;
    if (api->setting_int(api, "repair_leases", 1) &&
        api->hook(api, target, "ai_RunResourceMaster", (void *)run_lease_master, (void **)&g_run_lease_master))
        return 1;
    if (api->setting_int(api, "return_leases", 1) &&
        (api->hook(api, target, "amt_RetireExpiredRulers", (void *)retire_rulers, (void **)&g_retire_rulers) ||
         api->hook(api, target, "cm_RequestKillSpieler", (void *)request_kill, (void **)&g_request_kill)))
        return 1;
    return 0;
}

E1400_PATCH_EXPORT void __cdecl e1400_patch_release(const E1400PatchApi *api, E1400Target target)
{
    (void)target;
    api->log(api, "actions cancelled %u, leases given back %u, rulers' buildings handed over %u", g_cancelled, g_repaired,
             g_returned);
}
