# OpenGFX 8.0 package closure

The macOS W02 engine package contains a complete, pinned OpenGFX 8.0 baseset
in `OpenTTD.app/Contents/Resources/baseset`.  Its canonical 10-file identity
is [`tools/world3d/opengfx-8.0.lock.json`](../../tools/world3d/opengfx-8.0.lock.json).

`WORLD3D_OPENGFX_SOURCE_DIR` is an explicit absolute CMake input for every
non-dedicated macOS `WITH_WORLD3D_ENGINE=ON` build.  Configure fails when the
directory is a symlink, lacks one of the 10 locked files, contains an extra
file or subdirectory, or differs by size or SHA-256.  The install step copies
those exact files after the ordinary baseset install, so the package cannot
obtain its `OpenGFX` descriptor or referenced GRFs from a user, global, or
stale build directory.

The normal generated OpenTTD baseset is retained because it provides required
runtime assets such as fonts, `openttd.grf`, title data, and no-sound/no-music
descriptors. Its 18 permitted files are a separate inventory in
[`openttd-standard-baseset-allowlist.json`](../../tools/world3d/openttd-standard-baseset-allowlist.json).
Package admission allows exactly that inventory plus the locked OpenGFX files;
it does not treat the standard files as OpenGFX provenance.

The descriptor declares OpenGFX version 8.0 and references exactly six GRFs.
Both CMake package admission and the external package runner validate the
descriptor, all six GRFs, `license.txt`, `readme.txt`, and `changelog.txt`.
They reject symlinks, missing files, bytes different from the external locked
source, and any hidden, nested, or unlisted package entry. A successful static
check is not a physical package-run PASS.

The retained `license.txt` is the GNU General Public License version 2 text.
The lock records it as `GPL-2.0-only`; that aligns with OpenTTD's GPL-2.0-only
distribution licence.  This is build provenance and compatibility evidence,
not legal advice or a release approval.
