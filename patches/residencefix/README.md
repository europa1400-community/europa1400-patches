# Residence and home occupancy fix

Repeated transfers to the same owner preserve the owner's current residence.
When a residence comes in through a transfer, including inheritance, a
recipient who still owns their current residence keeps it. In other cases the
game's original residence type preference applies. A genuine transfer away
from the current owner can still clear that owner's residence.

When completion of a house changes its owner's residence, the move releases
one occupant from the previous home if its occupancy is positive. The patch
keeps the existing assignment and housing update for the new home.

Requires loader API 2 and German Gold 2.06, started through the launch bridge.

## Verification

The original inheritance and construction bugs were recorded in London.
To verify inheritance, inherit a residence of the same or higher type while
you own your current home. Check that the selected residence and its action
point bonus survive inheritance and removal of the inherited property. To
verify construction, move from a shared workers' home into a newly completed
house and check that the old home's occupancy decreases once.

The `residencefix` test covers owned and unowned residences, moves to a
completed home, and occupancy at zero.
