# Town, production and sabotage UI fixes

The town warning keeps the original threshold for appearing. When it appears,
it names the highest of the four problem scores and selects the severity text
within that subject. The normal town report still uses the original clauses.

A production row keeps the shortfall for its selected ingredient, even if a
later ingredient is also in short supply. The per-ingredient icons still
reflect each ingredient's own stock. The sabotage receipt uses the building's
current owner, like the confirmation dialog.

German Gold 2.06, loader API 2 and the game launch bridge are required.

The `quirk_fixes` test exercises the warning thresholds and subject selection
and the selected-ingredient write. In game, compare the warning with known
town scores, select an ingredient in a recipe with several shortfalls, and
confirm sabotage against a building that has changed hands.
