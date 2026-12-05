# Allocation registry autosave crash fix

German Gold 2.06 tracks up to 48,000 live allocations. Loading distinct
building interiors can fill this registry. Later allocations can succeed
without a tracking entry. If a character with queued actions is untracked,
the save routine can stop at an assertion and leave a truncated autosave.

The patch raises the startup capacity to 262,144 entries, approximately
4 MiB for the registry. This gives the interior cache more headroom. It
preserves the game's allocator and save format.

Requires loader API 2 and the game launch bridge. The loader verifies the
exact executable and the startup capacity operand before editing memory.

## Verification

An earlier hook was tested in the original game with the same capacity.
The test filled the registry past 48,000 entries before the round-start
autosave. With the original capacity the autosave failed at the tracking
assertion. With 262,144 slots it completed.

To verify this module, launch through the patch loader and check that the
registry initializes with 262,144 slots. Repeat the saturation test with
a disposable save, then verify that the autosave completes and reloads.

The `crash_patches` test checks the startup operand submitted to the loader
using a fake patch API.
