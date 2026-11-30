# C001: crash 1 to 2 game hours after loading

| | |
|---|---|
| Reported by | Puqepy (2026-11-21) |
| Build | Die Gilde Gold 2.06 DE, Steam, Direct3D 8 (`Europa1400Gold.exe`, `game-de-2.06-d3d8`) |
| Setup of the report | Windows; `game.ini` `historie=2`, `Bildmodus=DIRECTWINDO` |
| Save game | `GILDE_SAVEGAME_901.SAV` (originally the quick save `QUICKSAVE.SAV`), 1 416 746 bytes |
| SHA-256 | `adb9b0df9b33a8d71a275c5577199ae8cf9426081cb43c9fd40bdd77fe820cb7` |
| Status | reproduced; fixed by [harvestfix](../../patches/harvestfix/README.md) |

## Symptom

After loading, the game runs normally and then crashes without a visible cause, about one to two hours of game time
later. Loading the save again only repeats it.

## Reproduce

The save is a quick save, which the load menu does not list: copy it as `<game>\resources\gamedata\Saves\QUICKSAVE.SAV`
(keep a copy of your own quick save) and load it with the quick load key. Let the game run.

## Analysis

`logs/2026-11-21-reporter-crash-e1400trace.log` (the reporter's run with a diagnostic tracer): access violation at
`0x0054c135` in `he_UpdateErnten` (`0x0054bc00`, the update handler of harvest actions), while the action picks the
next plant; `ESI` points to action slot 249.

The save's action table (format of `ls_LoadActionsAndEvents`) holds two harvest actions on building 242:

| Slot | Serial | Issuer (index / id) | Worker | Plant | Started |
|---|---|---|---|---|---|
| 65 | 26971 | `0x013b` / 10629 (Trude Bankhauser) | 2283 | 181 | 1431, 13:05 |
| 249 | 26856 | `0xffff` / -1 (none) | 10119 (Sigmar Lütner, alive) | 182 | 1431, 12:07:16 |

Slot 249 is the crashing action. Harvest actions store their **issuer** (index at offset 8, id at offset 0xc)
separately from the **worker** (offset 0xb0). The worker is valid; the issuer is "none". When the action moves on to the
next plant, the handler reads the issuer's entry in the person table to fill in the follow-up harvest, without checking
for "none", and reads far behind the table.

How an action gets no issuer (code paths in guild-rebrew, German 2.06 addresses):

1. The farm AI (`ai_DispatchMeisterAction`, `0x00476e60`) issues harvests in the name of the building's owner: it reads
   the entity id of the owner's person slot without checking that someone still lives there. A freed slot holds id -1.
2. The action allocator (`he_CreateEventFromRequest`, `0x0052c660`) accepts id -1 as "no issuer".
3. The harvest start (`he_StartErnten`) checks only the worker, and the per-tick cancellation check
   (`he_CancelInvalidBuildingAction`, `0x0052d260`) skips actions without an issuer, so the action runs until it crashes.

How a building can point to a freed slot: leases (harvestable buildings) go back to the town when their holder dies
normally (`he_RunCharacterDeath` → `gm_TransferEntityBuildings`). Popes and emperors are ordinary rich citizens to the
lease auction (`he_RunPacht`), but their scheduled death (`amt_RetireExpiredRulers`, `0x0049b2a0`) removes them without
that step. In this save it is 1431, the year Martin V. ends in the game's historical table; his successor Eugenius IV.
is already present. Building 242 now belongs to slot 315 (Trude Bankhauser, created after Eugenius): a new person who
took the freed slot inherited the lease silently, so the newer harvest has a valid issuer again. That Martin V. held
this lease is likely, not proven (it needs an earlier save).

## Fix and test

[harvestfix](../../patches/harvestfix/README.md) ends harvest actions without a valid issuer before the handler runs.

`logs/2026-11-29-harvestfix-e1400patch.log` (Wine, decrypted Steam exe, crashlog and harvestfix active): the save is
loaded (`sha256 adb9b0df…`), and 36 seconds later harvestfix ends the action with index `0xffff` instead of the crash:

```
crashlog: savegame loaded: Gamedata\Saves\QUICKSAVE.SAV, 1416746 bytes, sha256 adb9b0df…
harvestfix: harvest action 0073AFEC has no character (index 0xffff): ended instead of crashing (1 so far)
```

The game keeps running. Players confirmed the fix in play.
