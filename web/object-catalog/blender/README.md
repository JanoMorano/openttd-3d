# Blender pilot

Model a shape in Blender and keep the catalog's texture projection and
checks. Units are trace units: a tile is 16 × 16 and a height level is 8.

Model in tile coordinates and pass the building's anchor. OpenTTD draws a
building sprite at its bounding-box origin (`dx, dy` in
`src/table/industry_land.h`) plus the sprite offset; the catalog anchor is
`[dy, dx]` because catalog x runs along OpenTTD y. Coal-mine tile 1 is
`anchor=0,7`, power-station tile 10 `anchor=2,1`. Without it the native
picture sits too high and the model is fitted to the wrong ground.

```sh
D=models/v2/BLENDER-PILOT-20261224
B=/Applications/Blender.app/Contents/MacOS/Blender
# 1. Native picture behind the camera (ground, building sprite).
node web/object-catalog/blender/make-reference.mjs $D/reference 2022 2013 anchor=0,7
# 2. Start shape from the current catalog mesh, then the scene.
node web/object-catalog/blender/export-catalog-obj.mjs <mesh.json> $D/start.obj
$B -b --python web/object-catalog/blender/openttd_scene.py -- $D/reference $D/start.obj $D/scene.blend
# 3. Model in Blender: open the .blend, Numpad 0 for the OpenTTD camera.
#    Only objects in the "model" collection are exported. Keep normals outward.
# 4. Export and compare with the native drawing.
$B -b $D/scene.blend --python web/object-catalog/blender/export_obj.py -- $PWD/$D/shape.obj
node web/object-catalog/blender/compile-blender-obj.mjs $D/shape.obj $D/candidate 2013 2022 anchor=0,7
```

`candidate/report.json` gives the 0° silhouette overlap and the share of
exactly matching colours. `candidate/views.png` shows the native drawing
and 0°, 90°, 180° and 270°. Object names become part names; a hidden face
takes the texture of a face of the same object that points the other way.

`blender-traces.mjs` puts the exported OBJ into the catalog with the same
anchor (`shiftParts` moves it to sprite-local coordinates). Shapes are built
by script: `build_headframe.py` (coal mine 1) and `build_substation.py`
(power station 10) with the parameters in `models/*.json`.

## Many shapes at once

Tiles and scenes are described as parametric JSON parts (`shape.mjs`), fitted
against the drawing in Node and only then built by Blender in one batch.

- `tile.mjs prep|view|score` works on one tile, `fit-shape.mjs` tunes its
  numbers; `install-tiles.mjs <jobs.json>` builds and registers finished
  tiles in `models/tiles.json`.
- `scene.mjs prep|view` works on shapes over several tiles or sprites (open
  mines, oil rig, fountains, sugar mine with its moving sieve);
  `install-scenes.mjs <jobs.json>` registers them in `models/scenes.json`.
- `../cut-tile.mjs` takes the single tiles out of a scene; `together`,
  `owners` and `poses` in `scenes.json` say what belongs to which tile.
- `../industry-layouts.mjs` composes whole industries from the published
  tiles, following the game's own layout tables.

## Construction stages

The game draws a tile with other sprites while it is being built. Those shapes
are jobs of the same installer with a `stage`:

    {"tile":2,"shape":".../t2/s2016/final.json","stage":{"sprite":2016,"ground":3924,"origin":[1,2],"also":[]}}

They go to `models/industry-tile-<N>-s<sprite>.{json,obj}` and are listed in
`models/stages.json`; `applyBlenderStages` puts them into the frames of the
recipe that drew that sprite. `at` and `label` name the frame directly when the
recipe never named the sprite. `also` is for other tiles with the same drawing:
check that the pixels are the same, because sprite numbers repeat between
climates (2072-2074 are firs in one climate and candyfloss in another).

`industry-layouts.mjs` then composes the unfinished whole industries from the
same frames, so a tile and the industry around it can never differ.

A `rear` or `fill` patch is `[x,y]` for 4x4 pixels, or `[x,y,width,height]` for
thin things such as poles.

`"native":{"sprite":...,"ground":...}` in a tile job is for a yard whose own
ground drawing is the thing to model (tiles 42 and 55).

## Depots, stations, bridges and other structures

`structures.mjs` copies from the game's tables (`src/table/{track,road,water,
station,bridge}_land.h`) which sprites a structure is drawn with and where.
`STRUCTURES` has single tiles with the building sprites as sources `a`, `b`, `c`;
`FRAMED` has those with several states or tiles, with named sources (`far`,
`near`, `pillar`, ...). They are scenes: `scene.mjs prep|view <id>`, then
`install-scenes.mjs` with `name`, `labels`, and `also` for rows that the game
draws the same. A part names its `source`, so a front wall never leaves its
pixels on what stands behind it. A `terrain` part replaces the automatic flat
ground. A tunnel is named by where it leads, so its mouth is on the other side.

Not shown: the glass of the station roof (the game only darkens what is behind)
and the palettes that tell some bridges apart.

## Tracks, roads and tram wires

`tracks.mjs` needs no Blender: it stacks the same sprites in the same order as
`DrawTrackBits` and the road drawing of the game, with rails slightly raised.
`tram-wires.mjs` holds posts, arms and wires as real geometry. Not shown: slopes,
snow on rails, and the catenary of electric rails.

## Vehicles

`vehicle.mjs` compares one shape with the eight native directions (d 0..7 = N,
NE, E, SE, S, SW, W, NW). The drawings are not one exact projection, so every
view has its own `scale` and `shift`. A face takes its pixels from the view that
looks at it most directly; `use` restricts the choice for a part, `rear` and
`fill` give patches `[d,x,y,w,h]` for faces that no view shows.

    node web/object-catalog/blender/vehicle.mjs prep engine-0 <dir>
    node web/object-catalog/blender/vehicle.mjs view engine-0 <dir> <shape.json> [loaded]
    node web/object-catalog/blender/vehicle.mjs install vehicles <jobs.json>

`install` writes `models/vehicle-N.json` and `models/vehicles.json`, and adds the
other engines whose pixels are the same. Equal sprite numbers are not enough:
another climate may show another vehicle under them. The nose is toward -z in a
shape file and faces the viewer in the catalog. Helicopters have no rotor.

The same sprite number is another drawing in another climate. Such drawings are
named `engine-N@C` (0 temperate, 1 arctic, 2 tropic, 3 toyland); the climates
come from `src/table/engines.h` (`engine-climates.mjs`). `paint:[d,x,y]` gives
all faces of a part the colour of one native pixel of direction `d`.
