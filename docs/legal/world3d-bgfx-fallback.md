# W02-024 — bgfx legal fallback audit

This is a bounded comparison record, not approval to introduce bgfx into the
product. The exact source triplet is in
[`tools/world3d/bgfx-20260826.lock.json`](../../tools/world3d/bgfx-20260826.lock.json).

## Observed minimum Metal closure

| Component | Evidence | Licence decision for GPL-2.0-only product |
| --- | --- | --- |
| `bgfx`, `bx`, `bimg` top-level licences | Each `LICENSE` has SHA-256 `ac2e0d253b1584316a36a0fae1d4407fa3ebcb15f27021ab479b23d27f0c9c08` and the BSD two-clause text. | Permissive in isolation. |
| `bgfx/src/renderer_mtl.cpp` | Line 13 includes `<metal-cpp/metal.hpp>`; the built `libbgfxRelease.a` contains `renderer_mtl.o` and `video_mtl.o`. | This is a runtime source dependency, not a build-only tool. |
| `bgfx/3rdparty/metal-cpp` | `LICENSE.txt` SHA-256 `f4e92c7fe2aa066e294c0da9d08683dc9fb741ee6e6debbfad99a0c96e07c1f2`; it is Apache-2.0 (Apple copyright). | **Blocked.** Apache-2.0 is not approved for the GPL-2.0-only release policy. No exception or waiver exists. |

The static core archive member inventory is retained in
[`runtime-archive-manifest.json`](../architecture/evidence/tasks/W02-024/runtime-archive-manifest.json).
It also contains `renderer_d3d11.o`, `renderer_d3d12.o`, and `renderer_vk.o`,
so an ordinary bgfx archive is broader than the intended Metal-only spike.
The audit terminates early on the direct Metal hard blocker and **does not
claim a complete linked or packaged closure** for every remaining archive
member; no eligible package was produced.

## Explicitly build-only/non-runtime candidates

`shaderc` pulls `glslang`, `spirv-cross`, `spirv-tools`, and Dawn/Tint
subtrees. Some contain Apache-2.0 material. They are not counted as runtime
dependencies in the row above, but W02-024 attempted an official arm64
`shaderc` build to make fixture shader binaries and it failed while linking
Tint (`Undefined symbols for architecture arm64`, make exit 2). Therefore
no shader compiler or generated shader binary is packaged, and no native-Metal
substitute was introduced. A future candidate must separately prove an
offline, licence-closed shader pipeline before this distinction can help it.

## Outcome

bgfx does **not** cure OGRE's GPL-2.0-only closure blocker in this locked
Metal configuration. Its Metal integration is blocked earlier by a direct
Apache-2.0 runtime dependency; the bgfx renderer is not eligible for the
required GUI/lit/depth fixture or production gate until the legal policy and
closure are resolved.
