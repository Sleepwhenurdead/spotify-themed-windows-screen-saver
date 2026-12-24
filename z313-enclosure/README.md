# Z313 satellite enclosure (from your Tripo model)

This is your Tripo speaker design, kept as is on the outside, hollowed out to hold one
Logitech Z313 satellite speaker. Print one set per speaker (two sets in total).

| File | What it is | Print orientation (as exported) |
|------|-----------|----------------------------------|
| `body.stl` | Front and main shell, with the real see-through honeycomb grille | Upright, standing on its flat underside |
| `back_cap.stl` | Removable back. It slides straight off backwards, held by 4 screws | Joint face down |
| `legs.stl` | The four feet, as one piece | Upside down, on the flat cut face |

## What changed from the Tripo model
- **Scale:** ×2.39 of the Tripo export. The assembled speaker is about **151 W × 152 D × 227 H mm**.
- **Grille:** the honeycomb dimples are replaced by real through-holes, in the same outline
  (4.4 mm cells, 1.2 mm ribs, 3 mm thick). The plate follows the model's curved grille surface, which curves back
  toward the sides, and a solid rim joins it to the frame all the way round.
- **Speaker space:** sized for the Z313 satellite (146.2 × 89.4 × 81 mm, narrowing to about 72 mm at the top),
  with 1.5 mm clearance all round and 10 mm behind for the cable. It leans back 10.7° like the grille.
- **Hollow shell:** a **¼" (6.35 mm) skin** following your shape, open inside. The inside is smoothed:
  the ridges that the outside grooves would leave inside are filled over, keeping at least 3 mm of wall at the grooves. The speaker stands on a 4 mm floor.
  Under that floor is a sealed hollow pocket. Plastic for body + cap: about 605 cm³ (body 435, cap 170),
  before your slicer's infill reduces it further.
- **Back cap:** splits off 30 mm in front of the back of the speaker space. The cable exits through a slot
  at the bottom of the cap's back wall.
- **Legs:** cut off just above the feet and screwed on from underneath.

The case was checked against a model of the speaker: no wall touches it, even with the speaker
grown by 1 mm on every side, and the cap slides 40 mm straight off without hitting anything.
Without an inner sleeve the speaker has a little room to move side to side. If it rattles, stick a couple of
foam or felt pads on its sides.

## Hardware per speaker
- 6 × M3 heat-set inserts (outer diameter 4 mm, 5–6 mm long):
  4 in the body's back joint face, 2 under the body for the legs.
- Back cap: 2 × **M3 × 16** (lower pair) and 2 × **M3 × 30** (upper pair), socket or button head.
  They go in from the back of the cap, through the counterbored holes.
- Legs: 2 × M3 × 8 mm screws, up through the holes in the legs.

## Printing
- **body.stl:** 151 × 144 mm footprint and **213 mm tall**, so your printer needs at least 215 mm of height.
  Use tree supports. They're needed inside the shell and under the overhangs on the outside.
  Everything inside is reachable through the back joint, apart from the sealed pocket under the floor.
  If your slicer puts a little support in there, leave it.
- **back_cap.stl:** 143 × 162 × 49 mm. Supports are needed inside, under its back wall.
- **legs.stl:** 125 × 146 × 14 mm. Supports only if your slicer flags overhangs.
- White PLA or PETG, 3+ walls, 15 % infill.

## Assembly
1. Press the inserts into the body: 4 in the back joint face and 2 underneath.
2. Screw the legs on.
3. Slide the speaker in from the back, face first. It stands on the floor, leaning back with the grille.
4. Run the cable out through the slot, put the cap on and screw it down with the 4 screws.

## Rebuilding
- `build/build_case.py` rebuilds all three parts from the Tripo mesh and `build/fit_out.npz`
  (scale, placement, clearance). Give it a fourth argument, a voxel distance-field file, to hollow the shell.
- `build/fit_cavity.py` contains the fit search that found the scale.
- The source mesh is the `speaker-model` release attachment on GitHub. It's too large to keep in the repository.
