# crashlog: crash reports that can be acted on

For every player (it runs in the game executable on each PC); it needs the game shim (`dinput8.dll`).

## The problem

The game writes no log. A crash report is usually "it crashed after a while", and most crashes depend on the save game
that was played. Without that save and the crash address, nobody can reproduce them.

## What the patch does

- **Save games:** every save game the game loads (`ls_LoadSavegame`) or writes (`ls_SaveGame`) is logged with its path,
  size and SHA-256 (`e1400patch\logs\e1400patch.log`). City files loaded for a new game are not logged.
- **Crashes:** fatal exceptions (access violation, illegal instruction, division by zero, stack overflow, ...) are logged
  with code, address as module + offset, thread, registers and the return addresses on the stack that point into the
  game's code. At most 10 per session.
- **Crash report:** after a crash in the game's code, or any exception nobody handles, the patch writes
  `e1400patch\crashes\crash-<date>-<time>.zip`:
  - `report.txt`: time, build, the crash in one line, the names of the last loaded and last written save game, the
    `game.ini` graphics mode and history setting;
  - `e1400patch.log`: this session's part of the loader log;
  - `loaded/<save>.SAV`, `written/<save>.SAV`: the last loaded and the last written save game.

  Paths in the report and the log are anonymised: the game folder becomes `<GAME>`, the user profile `%USERPROFILE%`,
  user folders under `Users`/`home` and the Windows user and computer names `<USER>`/`<COMPUTER>`. Save games are copied
  as they are (they contain the names chosen in the game).

  One report per session; the newest `keep` reports are kept.

Players attach the zip to an issue or send it on the community Discord. It contains save games; attached to an issue it
is public, and submitters are responsible for what they submit (see [../../cases/README.md](../../cases/README.md)).
Reproducible crashes become cases in `cases/`.

## Settings (`e1400patch.ini [crashlog]`)

| Key | Default | Meaning |
|---|---|---|
| `zip` | 1 | write the crash zip |
| `include_save` | 1 | put the last loaded and last written save game into the zip |
| `keep` | 5 | number of crash zips kept (older ones are deleted); 0 keeps all |

## How it decides that the game crashed

The handler sees exceptions first ("first chance", vectored handler), before the game's own handlers. The game does not
use exceptions for its normal work, so a fatal exception inside the game executable counts as the crash. Exceptions in
other modules (graphics driver, sound, Wine) are only logged: such modules sometimes raise and handle exceptions on
purpose. If one of them is not handled either, the unhandled exception filter writes the report. The report is written
on a thread of its own (the crashing thread may have no stack left), with a time limit of 10 seconds.

## Tests

- `tests/test_crashlog.c` (CTest `crashlog`, no game files): a stand-in for the executable with a fixed base plays
  `ls_LoadSavegame`/`ls_SaveGame` and crashes on purpose. Checked: save game lines in the log, the zip (valid, with
  report, log and both save games), no test path left in it, one report per session.
- Game (DE 2.06 D3D8, Wine): build identified in memory, both hooks applied, the loaded save game logged with the hash
  that matches the reported crash save.

Names and addresses come from guild-rebrew (`ls_LoadSavegame`, `ls_SaveGame`). The paths passed to them are relative to
`<game>\resources` (observed behaviour).
