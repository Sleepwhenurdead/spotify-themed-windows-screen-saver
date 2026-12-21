# Z313 satellite enclosure (from your Tripo model)

This is your Tripo speaker design, kept as is on the outside, hollowed out to hold one
Logitech Z313 satellite speaker. Print one set per speaker (two sets in total).

| File | What it is | Print orientation (as exported) |
|------|-----------|----------------------------------|
| `body.stl` | Front and main shell, with the real see-through honeycomb grille | Upright, standing on its flat underside |
| `back_cap.stl` | Removable back. It slides straight off backwards, held by magnets | Joint face down |
| `legs.stl` | The four feet, as one piece | Upside down, on the flat cut face |

## What changed from the Tripo model
- **Scale:** ×2.48 of the Tripo export. The assembled speaker is about **156 W × 158 D × 236 H mm**.
- **Grille:** the honeycomb dimples are replaced by real through-holes, in the same octagon outline
  (4.4 mm cells, 1.2 mm ribs, 3 mm thick). The speaker sits 12 mm behind it.
- **Cavity:** shaped like the Z313 satellite: 146.2 × 89.4 × 81 mm, narrowing to about 72 mm at the top.
  It has 2 mm clearance all round and 12 mm behind for the cable. It leans back 10.7° like the grille.
- **Hollow shell:** the outside is a **¼" (6.35 mm) skin** following your shape. A 3 mm sleeve around the speaker
  holds it in place behind the grille, and everything in between is empty. The hollows open at the back joint,
  so supports printed inside can be pulled out. That cuts the plastic from about 1,780 cm³ to 790 cm³
  (body 490, cap 300) before your slicer's infill reduces it further.
- **Back cap:** splits off 30 mm behind the speaker's front half. The cable exits through a slot
  at the bottom of the cap's back wall.
- **Legs:** cut off just above the feet and screwed on from underneath.

The case was checked against a model of the speaker: no wall touches it, even with the speaker
grown by 1.5 mm, and the cap slides 40 mm straight off without hitting anything.

## Hardware per speaker
- 8 × 6 × 3 mm neodymium disc magnets: 4 in the body's joint face, 4 in the cap's
  (2 at mid-height on the sides, 2 near the top on small pads).
  Glue them in with superglue. **Check the polarity before gluing:** stick each pair together first,
  then glue one magnet of the pair into each half so they attract.
- 2 × M3 heat-set inserts (outer diameter 4 mm, 5–6 mm long), pressed into the two holes under the body
- 2 × M3 × 8 mm screws, up through the holes in the legs

## Printing
- **body.stl:** 157 × 148 mm footprint and **221 mm tall**, so your printer needs at least 225 mm of height.
  Use tree supports. They're needed inside the speaker space and the hollows (both removable through the back joint)
  and under the overhangs on the outside.
- **back_cap.stl:** 148 × 194 × 66 mm. Supports from the build plate are needed inside, under its back wall.
- **legs.stl:** 130 × 152 × 15 mm. Supports only if your slicer flags overhangs.
- White PLA or PETG, 3+ walls, 15 % infill.

## Assembly
1. Press the inserts into the underside of the body, and glue in the magnets.
2. Screw the legs on.
3. Slide the speaker in from the back, face first. It rests on the sloped floor, leaning back with the grille.
4. Run the cable out through the slot, then push the cap on.

## Rebuilding
- `build/build_case.py` rebuilds all three parts from the Tripo mesh and `build/fit_out.npz`
  (scale and placement). Give it a fourth argument, a voxel distance-field file, to hollow the shell.
- `build/fit_cavity.py` contains the fit search that found the scale.
- The source mesh is the `speaker-model` release attachment on GitHub. It's too large to keep in the repository.
