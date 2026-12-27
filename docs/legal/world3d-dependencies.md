# World3D candidate dependency licence audit

## Scope and result

W02-003 covers only the offline OGRE-Next v3.0.0 candidate at commit
`75643c3997f5b6d2aa1d7bd8400b9be6736d9908`, archive SHA-256
`7818085243018178730bdbe85a84d358e49b3b19e3ff65e02d33b008e778210d`, and
RapidJSON v1.1.0 at commit `f54b0e47a08782a6131cc3d60f94d038fa6e0a51`,
archive SHA-256 `bf7ced29704a1e696fbccf2a2b4ea068e7774fa37f6d7dd4039d0787f8bed98e`.
The profile SHA-256 is `874e812740773b542e7a28e058c3cf0c70379ede0329d9c82cfee77d70dd4cad`.

Result: **PASS only for this observed closure**, subject to the macOS
system-library condition. It does not approve a production package or upstream
defaults. The exact machine ledger of all 30 W02-002 graph-node decisions is
[`docs/architecture/evidence/tasks/W02-003/audit.json`](../architecture/evidence/tasks/W02-003/audit.json),
with the full retained source/build/link closure in
`W02-003/re-admission-2026-08-28/closure-computed.json`.

## Reached provenance

The fail-closed verifier derives 367 compiled translation units and 884
recursive source inputs in both Debug and Release; it binds 865 active OGRE
inputs, 19 active RapidJSON headers, generated `OgreBuildSettings.h`, and the
47 exact HLMS runtime-media paths by content hash.

| Provenance | SPDX / LicenceRef | Primary evidence and obligation | Decision |
| --- | --- | --- | --- |
| OGRE core/HLMS/Metal/NULL and 47 HLMS media entries | MIT | upstream `COPYING`; retain notice | compatible |
| Geometric Tools Quaternion | BSL-1.0 | `OgreQuaternion.h/.cpp`; retain attribution | compatible |
| LLVM SmallVector | NCSA | `OgreSmallVector.h/.cpp`; retain NCSA notice | compatible |
| AssertLib and LwString | BSD-3-Clause | corresponding source/header notices | compatible |
| MurmurHash3 | LicenseRef-Public-Domain | `Hash/MurmurHash3.h/.cpp`; preserve provenance | compatible |
| NEON mathfun | Zlib | `neon_mathfun.h`; preserve notice | compatible |
| debugbreak | BSD-2-Clause | `debugbreak.h`; retain notice | compatible |
| OpenGUI UTFString | LicenseRef-OpenGUI-Relicense-Permission | `OgreUTFString.h`; express permission | compatible |
| RapidJSON | MIT | locked `license.txt`, 19 reached headers; retain notice | compatible |

## Generated, install and tool boundaries

Generated `OgreBuildSettings.h`, `plugins.cfg`, `resources.cfg` and build
metadata inherit only the locked OGRE build provenance. `plugins.cfg` enables
Metal and comments D3D11, GL3Plus, GLES, GLES2, Vulkan and ParticleFX.
`resources.cfg` is a raw upstream sample/test configuration, not a production
runtime configuration. The raw upstream install surface contains 606 regular
files (5 framework binaries, 6 framework resources, 581 headers, 12 CMake
files, 2 pkg-config files) and has a full path/content digest. It is build/audit
evidence only: W02-004 must re-audit a production stage.

The 13 tools (CMake, AppleClang, Xcode, xcrun, make, tar, gzip, patch, shasum,
Node, rg, otool and file) and the Xcode patch are host/build/audit inputs, never
linked, loaded, copied or packaged. FreeType is isolated and absent. zlib is a
discovered SDK configure input with no compiled/link/package edge.

## Dynamic macOS closure

The five framework binaries are `Ogre`, `OgreHlmsPbs`, `OgreHlmsUnlit`,
`RenderSystem_Metal` and `RenderSystem_NULL`; their content hashes and complete
`otool -L` maps are retained in the machine closure. The exact 13 OS nodes are
IOKit, Cocoa, Carbon, OpenGL, CoreVideo, AppKit, CoreFoundation, Foundation,
Metal, QuartzCore, libobjc, libc++ and libSystem. They are
`LicenseRef-Apple-System-Component`, dynamically supplied by macOS only.

GPLv2's system-library rule is a release condition, not a waiver or legal
advice: no Apple framework/dylib may be copied to the package. The observed
`OpenGL.framework` edge is from upstream `OgreMain`, not GL3Plus; W02-004/024
owns its architecture disposition.

## Hard rejections

The verifier rejects SPIRV-Reflect, bgfx, metal-cpp, D3D11, GL3Plus, Vulkan,
sample/test/media outside the 47-entry allowlist, unknown roots and forbidden
install payloads. Its self-test also rejects tampered graph identity/class/node
set, missing/duplicate/mutated decisions, a mutated primary licence, and an
inactive installed-file content mutation. Any new closure input reopens this
audit.
