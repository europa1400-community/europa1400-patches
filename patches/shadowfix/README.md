# Room shadow grid experiment

Rooms without terrain receive projected shadows on a separate height grid with
32 points per side. In the crypt, the walking grid has 128 points per side, so a
shadow cell spans roughly four walking cells. The receiver rejects triangles
whose corner heights differ by more than `trunc(25 / vertical_step)` to avoid
walls. Coarse sampling can therefore discard a large patch of floor near a
pillar base, stair or raised tile. The user confirmed the finer grid improves
shadows in-game. Version 0.1.3 also filters the chapel coffin decorations out of
receiver sampling to address the separate steep-triangle artifact below.

## Patch manager

Install shadowfix 0.1.5 and its matching loader build table, then launch with the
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

A second hook wraps the per-object grid sampler. On height-only mode-1 grids,
it excludes the skull and bone children of the chapel coffin-on-table assembly
from receiver heights. The engine samples the floor beneath them normally.
Other objects and grids go through the original callback. The filter does not
change the decorations' flags, meshes, hierarchy, navigation or casting behavior.
Version 0.1.4 additionally enables the coffin's caster bit for this same assembly,
as described below. Version 0.1.5 uses the stand's original projection height for
both that coffin and stand, preventing the parent caster from shifting the leg
shadows.

Look in `e1400patch/logs/e1400patch.log` for:

- `enabled by patch configuration; installing shadow_init hook (room grid side 128)`:
  the installed module was enabled through the normal patch configuration.
- `shadow_init completed: room grid side 32 -> 128 (requested 128)`: the callback
  actually ran and the stored side was read back as 128 after the write.
- `chapel receiver filter active: excluding coffin skull/bones from height sampling`:
  the chapel assembly was found and its decorative receiver samples were skipped.
  This is logged once per process, when the first matching node is encountered.
- `chapel coffin shadow casting enabled`: the matching coffin's caster flag was
  switched on during room-grid preparation.
- `chapel coffin/table projection anchored to stand feet (height ...)`: the
  assembly's shared plane was obtained from the stand's world bounds.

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
| `shadow_receiver_height` | `0x00457140` | cdecl, `(node, mesh, projector)`, floating result in x87 ST0 |
| `nav_grid_add_object` | `0x0045a9d0` | cdecl, `(node, grid)`, integer traversal result; returning 1 continues the walk |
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

## Chapel coffin receiver fix

The graveyard chapel's coffin stand had a separate shadow artifact after
refining the grid. The patched/unpatched screenshots show a steep dark wedge
under the coffin. A read-only live capture on 2026-12-04 confirmed the chapel
scene and an active 128-point receiver.

The scene's `ub_SARG_DECKEL` and `ub_TISCH2_STEINMETZ` nodes have both low exclusion
bits set in their navigation masks. Their child `ub_TOTENSCHAEDEL` and two
`ub_KNOCHEN` nodes do not. This is present in the authored scene and the live
objects. `scene_walk_with_context` (0x004379a0) still visits the children;
`nav_grid_add_object` (0x0045a9d0) evaluates each node's own mask against grid mode
1. Thus the coffin and stand do not supply receiver heights, while the skull and
bones do. The height-only span writer (0x00455f60) retains the highest eligible
height, so these props create raised islands over the floor. A single-height
field cannot also represent the floor beneath them at the same sample.

Concrete live evidence: grid sample (58, 64) quantizes a skull surface at about
24.624 scene units to a stored height of about 24.575. Neighboring floor samples
are about -0.404. Grid spacing is about 4.742 by 2.890 units, and the vertical
height-byte step is about 0.892111. The second triangle of cell (57, 63) has a
height-byte range of 28, exactly the allowed `trunc(25 / 0.892111)` limit. Its
world-height rise is about 24.979 units, and its normal implies a slope about
84.36 degrees from horizontal. The original receiver therefore accepts an
almost vertical triangle. Its usual 1.5-unit lift applies equally to all corners.

The renderer's rejection limit is an absolute height difference, not a slope
limit. Refining horizontal spacing does not reduce that allowed rise. This
explains why the resolution patch fixes coarse missing regions while leaving
this local wedge possible. The likely asset oversight is inconsistent receiver
exclusion on the decorative children; the authors' intent is not known.

Version 0.1.3 excludes those decorative receiver samples before rasterization,
leaving the floor samples intact. It recognizes only mesh nodes named exactly
`ub_TOTENSCHAEDEL` or `ub_KNOCHEN` with a direct `ub_SARG_DECKEL` parent that is
excluded from both grid modes. That parent must also have a direct mesh child
named `ub_TISCH2_STEINMETZ`, identifying the chapel's coffin-on-table assembly.
The sibling scan is bounded to 32 nodes and passes unexpected hierarchies through.

Only height-only grids with mode 1, an allocated height buffer and no navigation
entries are filtered. The callback returns success for the matched decorations,
so scene traversal continues. Their drawing/caster flags remain untouched.
Standalone bones/skulls, other coffins, navigation grids and other receiver
objects retain the original behavior. The match does not require the scene's
filename: initial scene loading fills the receiver before assigning that name.
Merely rejecting the steep triangles would leave holes where floor should receive
the shadow; the filter instead preserves the underlying floor height.

## Chapel coffin shadow-casting test

The authored chapel coffin has bit 0 of node byte `+0x215` cleared, while the
stand's bit is set. This was also observed in the read-only live capture. The
renderer checks that bit in `shadow_prepare_object` (0x00456ef0) and
`shadow_slot_update` (0x00457290); a cleared bit prevents generation of the coffin
shadow. Enabling it does not require registering a separate caster object.

Version 0.1.4 sets this one bit on the same chapel coffin assembly recognized by
the receiver filter, when it is visited during height-only room-grid preparation.
It preserves all other bits, object geometry and navigation masks. Repeated fills
leave the flag set without further changes. Other coffins, including coffin lids
without the chapel table child, retain their authored casting flags. The renderer
then performs its ordinary projector/frustum checks and shadow generation.

This is an experimental casting change requested after the receiver fix was
confirmed in-game. Check the coffin's floor shadow from several chapel camera
positions, the existing table shadow, and whether the steep receiver wedge stays
absent. Restarting with shadowfix disabled restores the authored caster setting.
No on-disk scene asset is modified.

## Shared projection-height correction (0.1.5 test)

The 0.1.4 screenshots show shifted table-leg shadows after coffin casting was
enabled. The geometry is unchanged. The table is a child of the coffin, and
`shadow_receiver_height` (0x00457140) can inherit the projection plane from a
shadow-casting ancestor's active slot. Turning on the coffin therefore changes
the table's plane as well. In the live geometry, the stand's lowest world bound
is about -6.854 and the coffin's about 22.794 before the per-instance height
adjustment: they are different projection references.

Version 0.1.5 uses the stand's independent feet plane for both the matched
coffin and that exact stand. Obtain the stand's eight world-space bounds through
the engine's existing mesh-bounds callback, select their lowest Y, and add its
per-instance shadow-height adjustment. This is the stand's ordinary static-mesh
reference before parent inheritance. Delegate every unrelated height query to the
original engine. Preserve object transforms, parent links, casting flags and
receiver sampling. If required stand data is unavailable or uses the alternate
height mode, retain the original height query. The bounds callback stays owned
by the engine; the wrapper only selects the projection reference from its result.

Interface: `shadow_receiver_height` is cdecl, returning a floating result in x87
ST0; its caller supplies `(node, mesh, projector)`. A node has mesh `+0x1cc` and
instance `+0x1ec`; the instance's world matrix starts at `+8` and its shadow-height
adjustment is at `+0x15f4`. The mesh header is at `+0x318`; its bounds callback at
`+0x1f0` is cdecl `(node, mesh, world_matrix)`, returning eight point records of
0x50 bytes with Y at +4 (`bgf_bounds_world`, 0x00455910, for the chapel stand).
No original bounds calculation or height-getter implementation is reproduced.

## Validation and remaining work

`test_shadowfix` installs the actual detour with MinHook over independent fixture
code. It checks forwarding of all original arguments, the post-call 32-to-128
stored-state change and log, repeated initialization, normal manifest/config
enablement and activation with no environment variable,
invalid/missing symbol handling, and hook-registration failures. The receiver
regression installs the second native hook, checks that the three chapel
decorations retain the floor sample, verifies unchanged object/caster bytes, and
exercises walking grids, grids with entries, unrelated names/parents, absent or
invalid stand relationships, already excluded children, and cyclic sibling lists.
Failure of the second hook registration is propagated for loader rollback. It does not
execute game code or prove an improvement in the crypt.

The 0.1.5 MSVC x86 Release run passed all 43 CTest cases and five Python tooling
tests, including the native receiver-filter regression. Repository checks and
`git diff --check` passed. The filter also matches exactly the three offending
decorations in the read-only chapel capture. The user confirmed that version
0.1.3 fixes the chapel receiver artifact in-game. Version 0.1.4 adds native-hook
regressions for enabling only the matched coffin's caster bit, preservation of
all other object bytes, repeated fills, and unchanged casting flags for other
names, hierarchies and grid types. The user reported shifted table-leg shadows
with 0.1.4; the parent-plane inheritance correction is described above.
The 0.1.5 native test reproduces that inheritance with a casting parent and checks
that both the coffin and table now use the stand's independent height. It also
checks the x87 return ABI, per-instance adjustment, exact assembly scope, unchanged
parent/flag bytes, delegation for unrelated objects, and missing/non-finite bounds
fallbacks. Failure of the third hook registration is propagated for rollback.
The visible result of the shared-plane correction remains pending.
The regression checks activation from the installed manifest default, explicit
loader-INI overrides, and an unset legacy environment variable.
The user tested the installed 0.1.1 build in-game and reported that it works.
The user later supplied patched/unpatched chapel screenshots; their remaining
coffin artifact is diagnosed above. Performance measurements remain outstanding.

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
