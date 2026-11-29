# C002: crash almost immediately after loading

| | |
|---|---|
| Reported by | Puqepy (2026-11-21) |
| Build | Die Gilde Gold 2.06 DE, Steam, Direct3D 8 (`Europa1400Gold.exe`, `game-de-2.06-d3d8`) |
| Setup of the report | Windows; `game.ini` `historie=2`, `Bildmodus=DIRECTWINDO` |
| Save game | `GILDE_SAVEGAME_902.SAV` (originally `GILDE_SAVEGAME_3.SAV`, slot 3), 763 478 bytes |
| SHA-256 | `b7a711b83d2d369e55035e410e43e1c87a271f548706e5a3f3da2fc327ee7c14` |
| Status | analysed from the report; same cause as C001, so [harvestfix](../../patches/harvestfix/README.md) applies (not yet run on this save) |

## Symptom

The game crashes a few seconds after loading the save, without a visible cause.

## Reproduce

Copy the save into `<game>\resources\gamedata\Saves\` and load it from the load menu; the save's own header names it
"slot 3".

## Analysis

`logs/2026-11-21-reporter-crash-e1400trace.log` (the reporter's runs with a diagnostic tracer): the first session used the
DirectDraw exe, which the tracer did not support; the second, with `Europa1400Gold.exe`, crashed with an access violation
at `0x0054c135` in `he_UpdateErnten`, the same place and the same cause as [C001](../C001-harvest-crash-after-loading/README.md):
a harvest action whose character index is `0xffff`.

A run under Wine with the tracer (without any fix) did not crash in our test; the reporter's crash happened on Windows.
The patched game has not been run on this save yet.
