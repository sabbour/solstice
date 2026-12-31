# Modulation assignment

Issue: #922. Spec: [Editor](../specs/EDITOR_UI.md#right-click-modulation-pop-up). Architecture: [Shared editor](../ARCHITECTURE.md).

## Find a destination

The knob already accepts a right-click and Shift+F10. Show these actions in its help. Keep the target in the title and show the initial amount beside the add action. A connection mark distinguishes an assigned knob from an empty one even at zero depth.

## Make the first connection

The matrix puts its add row after all routes. With a long preset, the user must scroll before the first edit. Keep the draft outside the scrolling list. Label both selectors and show the next step beside search. Keep committed rows separate from the draft so the user can compare the two.

The stored source uses the output index to distinguish macros. Keep that index when the pop-up reads a route. List all five outputs in the matrix, even in an empty preset. Each menu choice carries its original index so a change in display order cannot redirect an edit. Use the destination scale for the initial amount, as the pop-up does. A duplicate reveals the stored amount.

## Tests

Start with an empty matrix. Choose Macro 1 and Filter 1 Cutoff. Check the action and the signed amount in the pop-up. Remove the route and check the empty state again.
