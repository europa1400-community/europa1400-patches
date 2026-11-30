/* Stand-in for the game executable in the harvestfix test: functions and globals with the names and calling conventions
 * of the game symbols harvestfix uses. Every function records how it was called; the test reads the records. */
#include <windows.h>
#include <string.h>

#define PERSON_COUNT 768
#define PERSON_SIZE 0x21c

__declspec(dllexport) unsigned char gm_EntitySlotTable[PERSON_COUNT * PERSON_SIZE];
__declspec(dllexport) unsigned char *gm_CityEntity;

/* records */
__declspec(dllexport) int fx_cancel_calls, fx_cancel_state_seen; /* state on entry of the game's own check */
__declspec(dllexport) int fx_master_calls;
__declspec(dllexport) int fx_set_owner_calls, fx_set_owner_args[3];
__declspec(dllexport) int fx_kill_calls, fx_kill_id;
__declspec(dllexport) int fx_transfer_calls;
__declspec(dllexport) void *fx_transfer_from, *fx_transfer_to;
__declspec(dllexport) int fx_transfer_before_kill;
__declspec(dllexport) int fx_ruler_id = 4711;
__declspec(dllexport) int fx_transfer_kills; /* when set, the transfer itself requests a kill (recursion guard test) */

/* like the game: actions whose issuer is gone are cancelled; actions without issuer are left alone */
__declspec(dllexport) __declspec(noinline) void __cdecl he_CancelInvalidBuildingAction(char *action)
{
    unsigned short issuer = *(unsigned short *)(action + 8);
    fx_cancel_calls++;
    fx_cancel_state_seen = *(int *)(action + 0x70);
    if (issuer == 0xffff) return;
    if (*(unsigned short *)(gm_EntitySlotTable + issuer * PERSON_SIZE) == 0xffff) *(int *)(action + 0x70) = -2;
}

__declspec(dllexport) __declspec(noinline) int __cdecl ai_RunResourceMaster(char *master)
{
    (void)master;
    fx_master_calls++;
    return 1;
}

__declspec(dllexport) __declspec(noinline) void __cdecl cm_SendSetGebBesitzer(int building, int proprietor, int holder)
{
    fx_set_owner_calls++;
    fx_set_owner_args[0] = building;
    fx_set_owner_args[1] = proprietor;
    fx_set_owner_args[2] = holder;
}

__declspec(dllexport) __declspec(noinline) void __cdecl cm_RequestKillSpieler(int id, int mode)
{
    (void)mode;
    fx_kill_calls++;
    fx_kill_id = id;
}

__declspec(dllexport) __declspec(noinline) void *__cdecl gm_LookupEntityRecordById(int id)
{
    for (int i = 0; i < PERSON_COUNT; i++) {
        unsigned char *slot = gm_EntitySlotTable + i * PERSON_SIZE;
        if (*(unsigned short *)slot != 0xffff && *(int *)(slot + 4) == id) return slot;
    }
    return NULL;
}

__declspec(dllexport) __declspec(noinline) void __cdecl gm_TransferEntityBuildings(void *from, void *to)
{
    fx_transfer_calls++;
    fx_transfer_from = from;
    fx_transfer_to = to;
    fx_transfer_before_kill = fx_kill_calls == 0;
    if (fx_transfer_kills) cm_RequestKillSpieler(1005, 1);
}

/* calls the kill request the way the game's routine does (through the exported, hookable function) */
__declspec(dllexport) __declspec(noinline) void __cdecl amt_RetireExpiredRulers(void)
{
    cm_RequestKillSpieler(fx_ruler_id, 1);
}

__declspec(dllexport) __declspec(noinline) int __cdecl ls_LoadSavegame(const char *path) { return path != 0; }
__declspec(dllexport) __declspec(noinline) int __cdecl ls_SaveGame(char *path, char *slot, int flags) { return path && slot && flags >= 0; }

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved)
{
    (void)instance;
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        for (int i = 0; i < PERSON_COUNT; i++) *(unsigned short *)(gm_EntitySlotTable + i * PERSON_SIZE) = 0xffff;
    }
    return TRUE;
}
