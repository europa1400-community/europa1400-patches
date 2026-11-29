# harvestfix: crash of harvest tasks without a character

Every player needs it (it changes the game executable on each PC); it needs the game shim (`dinput8.dll`).

## What goes wrong in the original

Characters get their work as *actions*: entries in a fixed table that the game updates every tick, with one handler per
kind of work. An action remembers its character by index (16 bits at offset 8 of the action; 768 characters, `0xffff`
means none). Actions can outlive their character. In the reported saves a harvest action keeps running with index
`0xffff`; when it moves on to the next field, the harvest handler (`he_UpdateErnten`) uses the index unchecked, reads far
behind the character table and the game crashes with an access violation. Loading the save again only postpones the
crash: it comes back after a few minutes up to a few hours of game time.

## What the patch changes

Before the harvest handler runs, the patch checks the character index of the action. An index outside the character
table ends the action through the game's own `he_FreeAction`, the way finished actions end. Valid actions run the
original handler untouched. Each ended action is logged (`e1400patch\logs\e1400patch.log`, the first 20 per session).

Not fixed: the cause. Where actions lose their character is still open; about 15 other action handlers read the index
without a check as well, but no crash in them has been reported.

## Tests

- Cases [C001](../../cases/C001-harvest-crash-after-loading/README.md) and
  [C002](../../cases/C002-harvest-crash-right-after-loading/README.md) (DE 2.06 Steam, D3D8): reported saves that crashed
  in `he_UpdateErnten` with character index `0xffff`. With the patch, C001 logs the ended action 36 seconds after
  loading and keeps running (log in the case folder); confirmed in play.
- Builds: `game-de-2.06-d3d8` (tested), `game-en-gog-d3d8` (same function and layout in guild-rebrew; not played yet).

Names and addresses come from guild-rebrew (`he_UpdateErnten`, `he_FreeAction`); the action layout is observed behaviour.
