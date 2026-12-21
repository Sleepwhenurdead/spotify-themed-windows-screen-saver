# "Shard" Z313 satellite shroud (v2)

Faceted, low-poly 3D-printable enclosure for one Logitech Z313 satellite speaker. Print two.
It has a fine hex grille, a thick angled frame, a groove that wraps around the body behind the frame,
a diagonal groove on each side, and a splayed four-leg stand that leans the speaker back 10°.

Files:
- `z313_enclosure.scad`: parametric source (OpenSCAD 2021+)
- `shell.stl`: main body
- `panel.stl`: removable back panel
- `stand.stl`: stand
- `preview_*.png`: renders

## 1. Measure first
Defaults use Logitech's published satellite size: 146.2 H x 89.4 W x 81 D mm.
Some sellers swap width and depth, so measure your own speaker at its widest points.
- `spk_corner` is how much of each front-view corner can be cut away.
  Leave it at 8 unless your speaker has sharp corners; then lower it.
- After changing sizes, render `part = "check"`.
  An empty result means the speaker space sits fully inside the shell.

## 2. Print (all three parts print without supports, except under the grille)
| Part  | Orientation (as exported)       | Notes |
|-------|---------------------------------|-------|
| shell | standing on its flat back face   | Use tree supports "from build plate only" under the hex grille only; they reach it through the open back. About 152 x 213 x 104 mm. |
| panel | flat, outside face up            | No supports. |
| stand | upside down on its flat top pad  | No supports: the arches open upward. |

Use PETG or ASA if the speakers sit near a hot PC or in the sun; PLA is fine otherwise.
For the look in the reference photo, print the shell in white. Then fill the grooves
with grey paint pen, or lay 6 mm neon flex in the wrap-around groove.

## 3. Hardware (per speaker)
- 6 x M3 heat-set inserts (outer diameter about 4 mm, 5–6 mm long): 4 in the back rim, 2 in the bottom
- 4 x M3 x 8 mm button-head screws for the back panel
- 2 x M3 x 12 mm screws, fitted from under the stand into the bottom of the shell

## 4. Assemble
1. Press the inserts into the shell.
2. Screw the stand to the bottom of the shell.
3. Slide the speaker in face-first. Put its cable in the slot at the bottom of the back panel.
4. Fit the panel and screw it on.

## Tweakable
These are all in the Customizer sections at the top of the file:
- body facets (`rings` table)
- lean angle and stand height
- hex size and rib width
- groove sizes and positions
- panel fit, lip width and floor thickness
