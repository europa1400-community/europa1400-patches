# Room shadow grid experiment

Rooms without terrain receive projected shadows on a separate height grid with
32 points per side. In the crypt, the walking grid has 128 points per side, so a
shadow cell spans roughly four walking cells. The receiver rejects triangles
whose corner heights differ by more than `trunc(25 / vertical_step)` to avoid
walls. Coarse sampling can therefore discard a large patch of floor near a
pillar base, stair or raised tile. The user confirmed the opt-in build works in the game. A documented screenshot
pair would still help quantify the visual change.

## Patch manager

Install shadowfix 0.1.2 and its matching loader build table, then launch with the
patch manager's ordinary **Play** button. Installing the module is the opt-in:
its manifest uses `enabled=1`, like other installed patches. Removing it through
the manager restores the original room shadow resolution on the next launch.

No environment variable or standalone script is required. Version 0.1.1's extra
environment gate prevented a normal manager launch from activating the patch;
0.1.2 removes it while retaining the same post-initialization write. An old
`better-shadows.cmd` can be deleted after upgrading.

For manual control, set `shadowfix=0` or `shadowfix=1` under `[patches]` in
`e1400patch/e1400patch.ini` and restart the game. A previous explicit `shadowfix=0`
setting still overrides the manifest default. The current manager installs and
removes modules; it does not provide a separate loader-INI enable toggle.
A normal game shortcut still bypasses all executable patches, as with other
game-target modules. Use manager Play or the regular patch launcher.

## Behavior and diagnostics

The hook calls the original `shadow_init` with all seven arguments unchanged.
After initialization completes, it writes 128 to the engine's stored room grid
side. Reinitialization repeats this sequence. The engine retains its original
allocation, sampling, scene-switch, ownership and teardown behavior. This is a
fixed 128-point receiver, not a shared walking-grid object or a per-room resize.

Look in `e1400patch/logs/e1400patch.log` for:

- `enabled by patch configuration; installing shadow_init hook (room grid side 128)`:
  the installed module was enabled through the normal patch configuration.
- `shadow_init completed: room grid side 32 -> 128 (requested 128)`: the callback
  actually ran and the stored side was read back as 128 after the write.

The generic loader message `applied to game` alone does not establish that the
shadow callback ran or that the image improved. If the completion line is absent,
check the identified game build, symbol compatibility, patch enablement and use
of the patch launcher before comparing shadows.

## Interface knowledge

Supported build: German Gold 2.06, `game-de-2.06`.

| Interface | VA | Contract |
|---|---|---|
| `shadow_init` | `0x00456750` | cdecl, void; four 32-bit setup arguments, a byte option, a char alpha option, and a 32-bit room grid side |
| `shadow_grid_store` | `0x00456784` | `shadow_init + 0x34`; verified absolute store, relocated data address operand at +1 |
| Stored side | `0x006b89b0` | writable 32-bit engine state, consumed by room-grid creation |

Setup pushes 32 at `0x004391e8`; the immediate operand at `0x004391e9` is a signed
byte, so replacing it with 0x80 would pass -128. A one-byte operand edit can pass
64, but cannot pass positive 128. This limit does not apply to a C hook's 32-bit
argument: version 0.1.0 already passed 128 that way. Its unchanged visual result
has not yet been traced to a definite activation or rendering cause. Version
0.1.1 uses an explicit post-initialization write and adds activation evidence.

The stored side is written by initialization and read when creating room receivers
in `ed3_load_scene` (`0x00448360`) and `scene_switch` (`0x004432d0`, read at
`0x004436fc`). The reviewed cross-references show no other direct readers.
Shadow drawing consumes the created grid's dimensions, height data and steps;
its height-discontinuity rejection is unchanged. Terrain receivers and walking
grids are not resized. Runtime side effects still require in-game checks.

These are behavior/interface notes only. The wrapper is original code and
contains no original instructions or game data. Build-table signatures were
regenerated with `tools/build_table.py` against the matching executable using an
interface-only temporary catalog of reviewed names and addresses.

## Validation and remaining work

`test_shadowfix` installs the actual detour with MinHook over independent fixture
code. It checks forwarding of all original arguments, the post-call 32-to-128
stored-state change and log, repeated initialization, normal manifest/config
enablement and activation with no environment variable,
invalid/missing symbol handling, and hook-registration failures. It does not
execute game code or prove an improvement in the crypt.

The 0.1.2 MSVC x86 run passed all 43 CTest cases and five Python tooling tests.
The regression checks activation from the installed manifest default, explicit
loader-INI overrides, and an unset legacy environment variable.
The user tested the installed 0.1.1 build in-game and reported that it works.
No screenshot pair or performance measurements were supplied.

Compare the same crypt camera with shadowfix installed and removed, or with a
manual loader-INI override, fully restarting the game each time.
Save a screenshot pair and the completion log line. Check pillars, stairs and
raised tiles, move between rooms and return outdoors, and compare frame time and
memory across repeated transitions. Finer cells can change which triangles the
height rule rejects; broader scene coverage and repeatable comparisons remain useful.

A full 128-point grid has 16 times the samples of a 32-point grid. The maximum
full-grid floor cell/triangle count grows by roughly 16.8 times (127 squared
versus 31 squared); actual per-shadow work depends on its covered region. The
performance cost has not been measured. Shadow texture resolution is unchanged.
