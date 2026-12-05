# Ruler succession favour fix

Creating a pope or emperor used to replace both relationship tables for the
entire population. The patch initializes the incoming ruler's row and column
and keeps all other pairs intact. It consumes the same random draws in the
same order as the original. Existing saves keep their current relationships.

German Gold 2.06, loader API 2 and the game launch bridge are required.

The `quirk_fixes` test checks the initialized cells and the total draw count.
For an in-game check, compare relationships between unrelated characters
before and after a succession. Start from before the succession to observe
the preservation of those relationships.
