# Game builds

The game exists in several languages, distributions and patch levels. Patches address functions by name; a build table
maps the names of one exact build (identified by SHA-256) to addresses.

## Known builds

| Build id | Target | File | Game | Source of the names |
|---|---|---|---|---|
| `server-de-2.06` | server | `Server\server.dll` | Die Gilde Gold 2.06, German (GOG and Steam are identical) | decompilation `symbols/SERVER` |
| `game-de-2.06-d3d8` | game | GOG `GildeGold_TL.exe`, Steam `Europa1400Gold.exe` | Die Gilde Gold 2.06, German, Direct3D 8 | guild-rebrew `GOLDDE` |
| `game-en-gog-d3d8` | game | GOG `Europa1400Gold_TL.exe` | Europa 1400 Gold, English (GOG), Direct3D 8 | guild-rebrew `GOLDTL` |

Steam names the German executables like the English ones, swapped: Steam's `Europa1400Gold.exe` is the Direct3D 8 build
(`GildeGold_TL.exe` at GOG). The Steam file is encrypted (SteamStub), so its file hash matches no table; the loader
identifies it by the code hash once the game runs, and `e1400patch.exe status`/`check` report it as encrypted.

The catalog of game editions (language, distribution, version, DRM) is maintained in europa1400-database; build ids here
should be referenced there once it lists file hashes.

## Build table format

```ini
[build]
id=server-de-2.06
target=server
file=server.dll
sha256=<64 hex digits of the whole file>
text_sha256=<64 hex digits>   ; game tables: code hash, identifies the build in memory (see architecture.md)
description=...
[symbols]
srv_RecvFromClient=0x00009ac0,0x1a2b3c4d   ; RVA, signature
```

The signature is the FNV-1a hash of 16 file bytes at the RVA, with bytes of relocated absolute addresses counted as zero.
It identifies code without storing it.

**Data symbols** (globals such as `gm_CityEntity`) use the same format with signature `0x00000000`: data has no code
to sign, and its contents change at run time. `api->symbol` returns their address like any other symbol;
`e1400patch check` cannot find them in unknown builds by signature, so a new build needs them from its decompilation.

## Refreshing a table

Names and addresses come from a decompilation; only names listed in `builds/symbols/<target>.txt` are exported.

- **guild-rebrew** (public, [maci0/guild-rebrew](https://github.com/maci0/guild-rebrew)) covers the game executables:
  English D3D8 (`GOLDTL`), English DirectDraw (`GOLD`) and German D3D8 (`GOLDDE`). It is the source for the game tables.

  ```powershell
  uv run tools/build_table.py --target game --id game-de-2.06-d3d8 --rebrew $env:REBREW_DIR --module GOLDDE `
      --file GildeGold_TL.exe --description "Die Gilde Gold 2.06 DE, Direct3D 8 (GOG GildeGold_TL.exe, Steam Europa1400Gold.exe)"
  ```

  For an encrypted Steam file use a decrypted copy (e.g. made with Steamless) as `--file` and give the hash of the
  distributed file with `--sha256` and its name with `--file-name`; the code hash is the same.
- **German data symbols.** guild-rebrew has no data rows for the German builds yet. `--data-twins GOLDTL <English
  exe> <guild-rebrew>/docs/de/map-en-de.csv` derives them from the English rows: every pair of twin functions (same
  function in both builds) whose English copy uses the global votes for the operand at the same offset of the German
  copy, behind the same opcode bytes. Only a unanimous vote of at least 10 references from at least 5 functions is
  accepted; the table records the vote as a comment (`gm_CityEntity`: 105 of 105 votes from 58 functions,
  `gm_EntitySlotTable`: 660 of 660 from 319).
- **The private decompilation** (`DECOMP_DIR/symbols/<PROGRAM>/functions.csv`) is the source for the server table:

  ```powershell
  uv run tools/build_table.py --target server --id server-de-2.06 --program SERVER `
      --file "%GAME_DIR%/Server/server.dll" --description "Die Gilde Gold 2.06 DE (GOG, Steam): server.dll"
  ```

## A new game version shows up

1. `e1400patch.exe check <file>` (or `build/stage/e1400patch/e1400patch.exe check <file>`): identifies a known build or
   searches every known symbol by signature and reports which patches would find all their symbols.
2. If everything a patch needs is found uniquely, `check <file> --write <new build id>` writes a candidate table. Review
   it (the decompilation of that build, or at least a disassembler) before adding the build id to a patch's `[builds]`.
3. If symbols are missing, that build differs in code: it needs its own analysis (Ghidra project of that build, symbols
   ported by function hashes in the decompilation repository) and possibly a different patch implementation.

Example: the English GOG `server.dll` (a newer build) currently matches 9 of 26 server symbols by signature; supporting it
needs a port of the names in the decompilation repository first.

## Several decompiled builds

The decompilation repository rebuilds one canonical build per target (German 2.06). Further builds get symbol sets
(`symbols/<PROGRAM>_<variant>`) ported by function hashes; a separate rebuild is only needed where their code really
differs. Patches stay build-independent as long as the functions they use keep their meaning.
