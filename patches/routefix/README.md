# Route waypoint crash fix

German Gold 2.06 allows up to eight stops per route. The route editor tries
to write to a new stop even when adding it fails because the route is full.

The patch checks the result of the editor's append call. A full route skips
the update and follows the editor's normal cleanup path. The current route
and selection remain available, including for removing a stop and adding a
replacement. The eight-stop limit and existing routes are preserved.

Requires loader API 2 and the game launch bridge. The loader verifies the
exact executable and the call site before applying the in-memory edit.

## Verification

The original crash was confirmed in play by adding a ninth waypoint.
To verify the patch, create a route with eight stops and repeatedly try adding
a ninth. Confirm that the editor stays open with eight stops. Remove a stop,
add a replacement, and confirm the route. Save and reload to check that the
replacement persists.

The `crash_patches` test exercises the x86 stub with a simulated seven-stop
route and a full eight-stop route, checking both continuation paths and an
append after removing a stop.
