# Equipment worker cleanup

When a robber, thief, or guardsman leaves while **Equip** is open, the game
removes the worker and portrait but tries to free the weapon window as a
control. The window and its weapon controls remain on screen, and a HUD control
with the same numeric ID can be freed by mistake.

The patch uses the same window destructor as the Transport dialog uses for a
departing cart. It also clears the departing worker's six cached weapon slots
so a returning worker or a different occupant gets fresh controls when the row
is reused. The existing game code still decides when a worker has left and
where to place arriving workers.

Requires German Gold 2.06, the game launch bridge, and loader API 3.
The patch carries its own symbols in `builds/game-de-2.06.ini` inside the
patch folder.

## Verification

The `equipfix` test exercises two consecutive departures, with a neighboring
row left occupied. It checks the window IDs passed to the destructor, the
cleared item keys and control IDs, and the instruction edit used to pass the
row offset.

For an in-game check on German Gold 2.06, send two equipped workers outside
and open **Equip** before they leave. Select a departing worker's weapon.
Both departing rows should lose their portraits and weapon controls, any
remaining worker should still be selectable, and the HUD should stay intact.
Keep the dialog open until a worker returns and check their weapon controls
again. Repeat in the robber fortress, thieves' guild and guardsmen's building.
