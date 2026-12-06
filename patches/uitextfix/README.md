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

Version 0.1.1 initializes the ingredient shortfall at the start of each row.
Outdoor production also passes the batch count before the product name in
English, matching the localized singular and plural templates.
The town warning requires both localized text entries and formatted output
that fits the original warning buffer. The sabotage receipt uses a private
formatting buffer at the original dialog call site. A vacant owner slot or
empty receipt leaves the game's usual cleanup path to close the form.
The regression test exercises the town and sabotage stack layouts, missing or
unusable text, the warning buffer limit, and the production row reset.
