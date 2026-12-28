# Case for nuts Rev C

A two-part case held by two screws, 94.8 x 29.8 x 12.2 mm, with grilles for cooling. The corner over the SFP+ cage is open above the board.

**Status:** a first base and lid have been printed. The base was changed slightly after that, so this exact base, the insert and the pin cover have not been printed yet.

## Parts

| Print | Use | Stands on the bed on |
|---|---|---|
| `3mf/base.3mf` | always | its floor |
| `3mf/lid.3mf` | always | its roof (upside down) |
| `stl/insert.stl` | on a **bare** Flipper; leave it off when the Flipper wears its soft case | its flat side |
| `stl/pin-cover.stl` | without a Flipper, over the header pins | its closed end |

Also two M2 x 10 cap-head screws and two M2 hex nuts. M2 x 12 would stick out of the bottom.

Everything already lies the right way up. Suggested: 0.2 mm layers, 0.4 mm nozzle, 3 walls, no supports. PLA starts to soften at about 55 to 60 °C, and the module's chip has reached 74 °C on the open bench. If the plastic near the cage softens, print the base and lid in PETG.

## Cooling grilles: set these in the slicer

The base and the lid each have two solid **vent blocks**. Printed as bare infill, they become grilles in any pattern you like. **With normal settings they come out solid, and the case has almost no cooling.** Check the preview before printing: you should see through them.

1. Open `base.3mf` or `lid.3mf`. It is one object made of three parts. If the slicer asks, load it as a single object with several parts.
2. Select the two parts whose names start with `vent-` and give them their own settings:

   | Setting | Value |
   |---|---|
   | Top solid layers | 0 |
   | Bottom solid layers | 0 |
   | Walls (perimeters) | 1 |
   | Infill density | 20 to 30 % |
   | Infill pattern | honeycomb, triangles, grid or stars |

3. If the narrow vent in the lid still comes out solid, set the smallest area for sparse infill to 0 (PrusaSlicer: *Solid infill threshold area*).

Pick a pattern that is the same on every layer. Gyroid, cubic and 3D honeycomb shift from layer to layer and close up the holes.

For slicers that do not take the 3MF, load `stl/base.stl` with both `vent-floor-*.stl`, or `stl/lid.stl` with both `vent-lid-*.stl`, all at once as one object. Do not move them apart; they share one origin.

## Putting it together

1. Push the nuts into the pockets under the base.
2. Lay the board in the base, header plastic down into its two openings.
3. Put the lid on and tighten the screws until the board is held. A 0.15 mm gap between lid and base is intended.
4. On a bare Flipper, slide the insert over the pins first.

The J3 pads and the other test pads on the back can only be reached with the base off, so if you flash over USB-C, do it before closing the case.
