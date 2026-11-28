# Testing

## Without the game (CI)

`./scripts/build.ps1 -Test` (CTest):

- `core`: unit tests of the core and an end-to-end run of the loader against a test DLL: build identification, hooks by
  symbol and import, settings, unsupported build, disabled patch, newer API, a failing patch whose hooks are removed,
  detach.
- `cli`: install/uninstall/enable/disable against a scratch game directory.

`uv run tools/check_repo.py` checks the repository rules (no game files, manifests, build tables, symbols).

## With the game: session replays

A recording (`.e1rec`) logs every network and time input of the server and every byte it sent during a real
multiplayer session. `e1400replay` feeds the inputs back and compares every send:

```powershell
./scripts/replay.ps1             # loader without patches: must be byte-identical to the original
./scripts/replay.ps1 -Patches    # with the staged patches (netfix diverges by design, see patches/netfix)
./scripts/replay.ps1 -Original   # baseline: the original alone
```

Recordings and noise masks live outside this repository (default: `DECOMP_DIR\bin\recordings`,
`DECOMP_DIR\tests\server`), because recordings contain save games and IP addresses. A noise mask lists the bytes in which
the original differs from its own recording (it sends uninitialized stack bytes in command `0x20`); learn one with
`e1400replay <rec> <original> --original <original> --learn <mask>`.

Patches that change behaviour on purpose (fixes) cannot be byte-identical to old recordings; they need fault injection
in the replayer or new recordings with the fix active, documented with the patch.

## In the game

`./scripts/install-dev.ps1` installs the build into `GAME_DIR` (non-destructive) and shows the status; the VS Code task
"Run game" starts it, "Show loader log" shows the log. `./scripts/install-dev.ps1 -Uninstall` removes it again.

## Executable launch bridge

CTest `launch` starts a source-built fixture executable through the native x86 launcher. A fixture mod hooks its
`GetTickCount` import and edits a fixture-owned startup constant through API v2; the fixture writes both observed values
on entering `main`, proving that the game target was attached and modified before gameplay starts. The same test checks disabled patches, unknown builds, paths containing spaces, and
missing-runtime and rejected-initialization failures without starting the fixture. It uses no game files.

After building, verify a real game with the updated manager's Play button for both renderers. Check that the log records
`attach game`, then host, leave, and host again: game hooks must remain active while server hooks detach and reattach.
Check Windows compatibility settings/elevation and Linux/Wine separately; the fixture does not establish those results.

## API v2 transactions and SDK

CTest `edits_*` uses our own code/data fixture with an API v2 consumer. Cases cover queued visibility, replacement-buffer
ownership, malformed requests, wrong targets, undeclared symbols, expected-hash/live-symbol mismatches, relocations and
IAT rejection, normal and hot-patch hook conflicts, independent mods, dependency failures/cycles, cross-page protection
restoration, detach and repeated attach. A separate test runtime injects protection, write, cache, restoration and hook
activation failures; controls are compiled out of the shipped runtime. A child-process test verifies that an unrecoverable
rollback logs a fatal error and exits instead of continuing. Legacy fixture modules use the frozen `tests/api_v1.h` SDK.
The public SDK example is also compiled by the test build.

`python -m unittest discover -s tests -p test_build_tools.py` tests patch-site aliases, offline edit hashes, build identity
checks and SDK/release packaging with synthetic source-built data. It is part of `scripts/build.ps1 -Test` and CI.
These tests do not establish real-game compatibility for a new patch; each game patch still needs its own evidence.
