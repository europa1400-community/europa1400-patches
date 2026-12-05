# Ransom and divorce display fix

The highest combat ransom option now displays the value of 90% of the cargo.
The divorce confirmation shows the actual settlement of 8% of wealth. The
first two ransom options, affordability checks, and transactions keep their
original calculations.

Requires loader API 2 and German Gold 2.06, started through the launch bridge.
The patch edits the ransom preview's rate operand and removes the unpaid
surcharge from the divorce confirmation's amount.

## Verification

In a disposable save, compare the three ransom quotes against 10%, 50%, and
90% of the attacked carts' market value. Confirm that the last option still
settles at 90%. Open the divorce confirmation and compare the preview with
the payment recorded on acceptance.
