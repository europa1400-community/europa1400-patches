# harvestfix: crash of harvest tasks without an issuer

Every player needs it (it changes the game executable on each PC); it needs the game shim (`dinput8.dll`).

## What goes wrong in the original

Characters get their work as *actions*: entries in a fixed table that the game updates every tick, with one handler per
kind of work. A harvest action stores its **issuer** (the person in whose name the work is done: index at offset 8, id
at offset 0xc; `0xffff`/-1 means none) separately from its **worker** (offset 0xb0). The farm AI can create a harvest
without an issuer when the building's owner slot is empty (see [case C001](../../cases/C001-harvest-crash-after-loading/README.md)),
and nothing cancels such an action. When it moves on to the next plant, the harvest handler (`he_UpdateErnten`) reads the
issuer's person entry without a check, reads far behind the person table and the game crashes with an access violation.
Loading the save again only postpones the crash.

## What the patch changes

Before the harvest handler runs, the patch checks the issuer index of the action. An index outside the person table
ends the action through the game's own `he_FreeAction`. Valid actions run the original handler untouched. Each ended
action is logged (`e1400patch\logs\e1400patch.log`, the first 20 per session).

Not fixed yet: the cause (see the case). About 15 other action handlers read the issuer without a check as well, but no
crash in them has been reported.

## Tests

- Case [C001](../../cases/C001-harvest-crash-after-loading/README.md) (DE 2.06 Steam, D3D8): a reported save that
  crashed in `he_UpdateErnten` with issuer index `0xffff`. With the patch, C001 logs the ended action 36 seconds after
  loading and keeps running (log in the case folder); confirmed in play.
- Builds: `game-de-2.06-d3d8` (tested), `game-en-gog-d3d8` (same function and layout in guild-rebrew; not played yet).

Names and addresses come from guild-rebrew (`he_UpdateErnten`, `he_FreeAction`); the action layout is observed behaviour.
