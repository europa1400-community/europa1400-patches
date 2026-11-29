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

`logs/2026-11-21-reporter-crash-e1400trace.log` (the reporter's run with a diagnostic tracer):

- access violation at `0x0054c135`, inside `he_UpdateErnten` (`0x0054bc00`, the update handler of harvest actions), while
  the action moves on to its next field;
- the read address is the character table plus `0xffff` entries: the action's character index (16 bits at offset 8) is
  `0xffff`, "no character", and the handler uses it without a check.

So a harvest action outlived its character. Where actions lose their character is not known yet; about 15 other action
handlers read the index the same way.

## Fix and test

[harvestfix](../../patches/harvestfix/README.md) ends harvest actions without a valid character before the handler runs.

`logs/2026-11-29-harvestfix-e1400patch.log` (Wine, decrypted Steam exe, crashlog and harvestfix active): the save is
loaded (`sha256 adb9b0df…`), and 36 seconds later harvestfix ends the action with index `0xffff` instead of the crash:

```
crashlog: savegame loaded: Gamedata\Saves\QUICKSAVE.SAV, 1416746 bytes, sha256 adb9b0df…
harvestfix: harvest action 0073AFEC has no character (index 0xffff): ended instead of crashing (1 so far)
```

The game keeps running. Players confirmed the fix in play.
