# AI grave tending fix

A cemetery master checks for a compost heap before assigning an idle
worker to tend the grave that needs the most care. The lookup used the
object's class even though the compost heap is identified by its type.
Changing the lookup to use the object type lets the original schedule
and grave selection work when a compost heap is present.

German Gold 2.06, loader API 2 and the game launch bridge are required.
The loader verifies the executable, patch site and original operand
before applying the one-byte edit in memory. Start through the launch
bridge and restart after toggling the patch.

## Verification

The earlier `guild-hook` test of this change recorded grave-care actions
shortly after 07:00, 12:00 and 18:00. Workers were seen tending graves.

The `gravefix` test validates the filter edit sent to the loader and
checks that the module propagates an edit failure. To verify the standalone
patch in game, use a master-run cemetery with a compost heap, a grave
that needs care and an idle worker. Observe the worker around one of
the scheduled checks. Repeat with the patch disabled from the same
starting save for comparison.
