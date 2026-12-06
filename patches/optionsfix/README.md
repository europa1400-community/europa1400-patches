# Sound and colour options fixes

Cancel and Escape reapply the committed audio settings after the sound
sliders have previewed new volumes. Confirming the dialog saves as before.

The graphics settings writer and the gamma controls round percentages back
to the nearest integer. This prevents a stored value such as 33 from becoming
32 because the internal floating-point representation is slightly lower.

German Gold 2.06, loader API 2 and the game launch bridge are required.

The `quirk_fixes` test exercises the actual x87 rounding stub. In game, preview
lower sound and music volumes, cancel with both the button and Escape, and
verify the original volumes return. Save graphics options repeatedly, then
reopen the gamma controls and verify that the values stay the same.
