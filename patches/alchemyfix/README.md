# Alchemist formula research fix

In the German Gold 2.06 executable, the formula book checks whether the alchemist
can discover a new formula when the player clicks Improve. At capacity that check
shows the knowledge-exhausted warning, while Invent silently fails to start research.

Improve now submits the selected formula to the original refinement routine. Invent
uses the game's knowledge-based slot check and shows the original localized warning
at capacity. With room for another formula, it calls the original invention routine,
which still chooses the recipe and starts research.

The `alchemyfix` test exercises the Invent call with space available, at the
six-formula limit, and at a lower knowledge limit. It also checks that the Improve
edit jumps to the original refinement argument setup before touching the stack.

In-game verification: open the formula book with an idle alchemist who knows six
formulas. Click Invent and dismiss the warning. Select a formula below full
proficiency, click Improve, and check that research starts and increases its
proficiency on completion. Repeat Invent and Improve with spare capacity.
