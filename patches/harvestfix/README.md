# harvestfix: leases of dead rulers and the harvest crash

Every player needs it (it changes the game executable on each PC); it needs the game shim (`dinput8.dll`). In
multiplayer all players need the same version.

## What goes wrong in the original

Leases (forests, fields, mines, pastures) belong to a person and go back to the town when that person dies a normal
death. Popes and emperors take part in lease auctions like rich citizens, and with 16 million in cash they often win.
When their office ends on the date of the game's historical table, the game removes them directly, without returning
their leases. The lease keeps pointing to the freed person slot.

The lease AI works every lease in its owner's name: it issues harvesting, mining, animal and herb work with the owner as
*issuer*. For a freed slot the issuer is "none" (`0xffff`). The game never cancels such actions (its per-tick check
skips actions without issuer), and the handlers of harvesting, mining and animals read the issuer's person entry without
a check. Harvesting crashes when it moves on to the next plant: minutes to hours of game time after the pope's death or
after loading such a save. Loading again only postpones the crash.

In multiplayer the game refuses requests with an unknown issuer, so there is no crash, but such a lease stops working.
If a new person takes over the freed slot, the lease silently passes to that person.

The analysis with the code paths is in [case C001](../../cases/C001-harvest-crash-after-loading/README.md).

## What the patch changes

1. **Saves that already contain such work stay playable.** Lease work without issuer gets the state the game gives
   work whose issuer died; the game's own handler then ends it and gives the plants back, and the lease AI frees the
   worker for new work.
2. **Leases without owner are repaired** (`repair_leases`). When the lease AI is about to work a lease whose owner slot is
   empty, the lease goes back to the town instead, as on a normal death, and the AI skips that lease for this run, so no
   work without issuer is created. If the change has not taken effect after 200 lease AI runs (for example because the
   same save was loaded again), it is sent again. A save in which a pope already died holding a lease is repaired as
   soon as the AI looks at it, unless a new person has taken the slot in the meantime.
3. **The cause** (`return_leases`). Before a ruler leaves office, the game's own estate transfer hands the ruler's
   buildings to the town, as for a normal death without heir.

Each repair is logged in `e1400patch\logs\e1400patch.log` (the first 20 of each part per session).

## Settings (`e1400patch.ini [harvestfix]`)

| Key | Default | Meaning |
|---|---|---|
| `repair_leases` | 1 | give leases whose owner no longer exists back to the town |
| `return_leases` | 1 | rulers hand their buildings to the town when their office ends |

Part 1 is always on.

## Tests

- `tests/test_harvestfix.c` (CTest `harvestfix`, `harvestfix-settings-off`; no game files): a stand-in for the
  executable checks each part, including that the game's own cancel check still runs first, work kinds against other
  kinds, the repeat of a lease repair that did not take effect, building id 0, no town before a game is loaded, and both
  settings off.
- Game (DE 2.06 D3D8, Wine): the reported save and two test saves derived from it, five runs covering each part and
  the cause itself (with and without the patch); results and logs in [case C001](../../cases/C001-harvest-crash-after-loading/README.md).

Names and addresses come from guild-rebrew (`he_CancelInvalidBuildingAction`, `ai_RunResourceMaster`,
`amt_RetireExpiredRulers`, `cm_RequestKillSpieler`, `cm_SendSetGebBesitzer`, `gm_LookupEntityRecordById`,
`gm_TransferEntityBuildings`, `gm_CityEntity`, `gm_EntitySlotTable`); the German data addresses are derived as described
in [docs/builds.md](../../docs/builds.md).
