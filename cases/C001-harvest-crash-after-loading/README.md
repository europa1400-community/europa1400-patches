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

[harvestfix](../../patches/harvestfix/README.md) 0.2.0 has three parts: lease work without issuer is cancelled like
work whose issuer died (1), leases with an empty holder slot go back to the town (2, `repair_leases`), and rulers hand
their buildings to the town before they leave office (3, `return_leases`).

Two test saves derived from this one (same reporter's save, only the holder slot of forest 242 changed, offset 0x27 of
its building record):

| Save | Forest 242 held by | SHA-256 |
|---|---|---|
| `T2_EMPTY_OWNER.SAV` | slot 767, which is empty (the state after a ruler's death, before the slot is reused) | `1748e790…` |
| `T3_POPE_LEASE.SAV` | slot 158, the current pope Eugenius IV. | `688cdd45…` |

For T3 the pope's office has to end in the save's year: in a copy of the game, change Eugenius IV.'s end year in
`resources\gamedata\ai\HISTORICAL.DFN` from 1447 to 1431 (the 32-bit value 8 bytes after the start of his entry, which
begins 12 bytes before the name). Load the saves as `QUICKSAVE.SAV` (see above).

Game tests, 2026-11-30, Wine, decrypted Steam exe, harvestfix 0.2.0 (logs in `logs/`, played with the window focused):

| Test | Save | Settings | Result |
|---|---|---|---|
| A | this save | defaults | the broken harvest (slot 249) is cancelled 12 s after loading; a full game day without crash |
| B | T2 | `repair_leases=0`, `return_leases=0` | the lease AI issues new harvests without issuer for forest 242 about once a second; all cancelled, no crash (diagnosis confirmed) |
| C | T2 | defaults | 2 s after loading `building 242: owner slot 767 is empty, lease given back to the town`; no new work without issuer; in the game the forest belongs to Nürnberg |
| D | T3 | `repair_leases=0` | early 1432 the pope dies: `ruler 10621 leaves office: buildings handed to the town first`; saved afterwards, forest 242 is held by the town (slot 0) |
| E | T3 | both off | the pope dies; saved afterwards, forest 242 is still held by the now empty slot 158 (the game shows no holder, the info tab the town as proprietor), and the lease AI issues work without issuer at once (kind 0x04 in winter) |

E reproduces the cause, D shows part 3 preventing it, B and C show the effect on a damaged save and part 2 repairing
it, A shows part 1 keeping the reported save playable.

Earlier, version 0.1.0 (which ended the action directly) was tested with this save on 2026-11-29
(`logs/2026-11-29-harvestfix-e1400patch.log`), and players confirmed it in play.
