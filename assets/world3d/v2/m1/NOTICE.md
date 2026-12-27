# M1 authored voxel menu source

OpenGFX Graphics Base Set for OpenTTD
Copyright (C) 2007-2016 by the OpenGFX team.

OpenGFX references are from version8.0, commit
`e68bd9b7cb60305aa98c687b6836e0e0b08e2847`. Exact upstream GPLv2 text,
README/credits, authorship overview, selected source PNGs and sprite mappings
are retained in `reference/`; see `provenance.json` for every hash and URL.
These reference images are authoring evidence, **not runtime textures**.

The new explicit voxel volumes and palette in `menu.vox.json` are appearance
adaptations authored for OpenTTD-3D in2026 with Codex. They are provided under
GPL-2.0-only, without warranty, together with editable source. No NewGRF or
Voxel Tycoon asset is included. Exact upstream contributor credits remain in
`reference/OpenGFX-README.md` and `reference/OpenGFX-authoroverview.csv`.

Axes are right-handed X/right, Y/up, Z/front, voxel size0.125. Integer bounds
are occupied-cell minimum inclusive and maximum exclusive; anchors may lie on
the exterior. Panel/control volumes include backs, bevels, sides and a distinct
front. The layered grass/earth/rock/water island and leafy tree are decorative
menu sculptures, not authoritative gameplay terrain or a replacement generator.
Colours are newly chosen sRGB approximations inspired by the exact references,
not asserted pixel samples. Runtime materials must convert them to linear RGB.

Compile offline from the repository root:

```sh
node tools/world3d/compile-v2-voxel-pack.mjs \
  --source assets/world3d/v2/m1/menu.vox.json \
  --provenance assets/world3d/v2/m1/provenance.json \
  --output build/v2/W36-001/menu.pack.json
```

The pack contains explicit exterior positions/normals/material indices and
triangles, not billboards. No runtime download or authoring dependency is
required. W36-001 verifies the source/compiler; actual rendered appearance,
text, input and menu completion are later W36 tasks, not inferred here.

W37-009 adds `road.vox.json` as a newly authored GPL-2.0-only procedural
appearance recipe: raised asphalt/curb voxel cells follow original native road
bits and height. `road.provenance.json` pins the retained OpenGFX8.0 infra06 PNG
and base-1309 road mappings. Those files are visual/category references only;
road volume is generated from the authoritative map, not a textured sprite.
No NewGRF road art is included. Optional example roads are built by original
OpenTTD commands after generation, not claimed as generator output.
