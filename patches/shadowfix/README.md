# Room shadow grid fix

Rooms without terrain receive projected shadows on a separate height grid with
32 points per side. A crypt can have a 128-point walking grid, so one shadow cell
spans roughly four walking cells. The receiver rejects a triangle when its corner
heights differ by more than `trunc(25 / vertical_step)`, preventing projection onto
walls. With coarse sampling, a pillar base, stair or raised tile can therefore
remove a large straight-edged patch of otherwise valid floor shadow. The fixed
32-point size appears to be a performance choice, rather than a corrupted value.

`shadowfix` hooks `shadow_init` and forwards every argument except the final grid
side, which becomes 128. The original engine then creates and reuses the room
shadow grid as usual, including its original height sampling, ownership, teardown,
and scene transitions. It does not share the walking grid or resize per room.
The receiver's wall-rejection rule, shadow texture resolution, terrain shadows,
and navigation remain unchanged.

## Interface knowledge

Supported build: German Gold 2.06, `game-de-2.06`.

`shadow_init` at VA `0x00456750` is cdecl, returning void. Its seven stack arguments
are four 32-bit setup values, a byte option, a char alpha option, and the 32-bit
room receiver side. Engine setup at `0x00439020` passes 32 for the last argument;
initialization stores it at `0x006b89b0`. Room loading (`0x00448360`) and scene
switching (`0x004432d0`) use that value when creating height-only receiver grids.
Subsequent refills retain the allocation. Only those two creation sites read the
stored side in the reviewed build.

These are behavior/interface notes only. The wrapper is original code; no original
instructions or game data are included. The build-table signature was generated
with `tools/build_table.py` against the matching executable using a temporary
interface-only catalog of reviewed names and addresses.

## Validation

`test_shadowfix` exercises the actual module entry point and installed detour with
a synthetic original callback. It checks the 32-to-128 argument change, forwarding
of the other six arguments, repeated initialization, rejection of unsupported
API/target inputs, and propagation of hook-registration errors. It uses no game
files or recordings.

Validation: the MSVC x86 `scripts/build.ps1 -Test` run passed all 43 CTest
cases and five Python tooling tests. The repository check and `git diff --check`
passed in the source checkout.

In-game visual and performance verification remains pending. With the patch
disabled and enabled, compare the same crypt view near pillars, stairs and raised
floor tiles, then visit other rooms and return outdoors. Check for smaller missing
shadow regions, intact wall rejection, unchanged terrain shadows, and stable frame
time and memory across repeated transitions.

Height samples increase from 1,024 to 16,384, so sampling and receiver work can
increase. Finer sampling cannot guarantee elimination of every shadow artifact.
