# "Razorback" Z313 satellite shroud

Aggressive, angular 3D-printable enclosure for one Logitech Z313 satellite. Print two.

Files: `z313_enclosure.scad` (parametric source), `shell.stl`, `panel.stl`.

## 1. Measure first
Defaults use Logitech's published satellite size: 146.2 H x 89.4 W x 81 D mm.
Some sellers swap width and depth, so measure your own speaker at its widest points.
If needed, change `spk_w / spk_h / spk_d` in the Customizer and re-export.
The cavity adds 1.5 mm clearance per side, plus 12 mm behind the speaker for the cable.

## 2. Print
| Part  | Orientation                          | Notes |
|-------|--------------------------------------|-------|
| shell | flat back face on the bed (as exported) | Supports "on build plate only", needed only under the hex grille (reachable through the open back). 3 walls, 15 % gyroid. About 117 x 188 x 114 mm. |
| panel | flat, outside face up (as exported)  | No supports. Print it in an accent colour (red, or translucent for RGB). |

Use PETG or ASA if the speakers sit in sun or near a hot PC. PLA is fine otherwise.

## 3. Assemble
1. Press four M3 heat-set inserts (OD about 4 mm, 5–6 mm long) into the back holes.
   For self-tapping screws instead, set `use_inserts = false`.
2. Slide the speaker in face-first. Route its cable down the slot in the panel.
3. Fit the panel and fasten it with 4 x M3 x 8 button-head screws.
4. Optional: stick 10 mm rubber bumpers into the four foot pockets.

## Optional RGB
A 6.2 x 3.5 mm channel around the grille takes 6 mm silicone neon flex or EL wire.
A hole at the top of the channel leads into a groove in the cavity ceiling, so the wire
runs over the speaker and out the back. Turn this off with `led_channel = false`.

## Tweakable
Hex size and rib width, claw vents, cable slot size, panel fit (`fit`), lip width,
wall and floor thickness: all of these are in the Customizer sections at the top of the file.
