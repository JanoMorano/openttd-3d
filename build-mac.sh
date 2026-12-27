#!/bin/bash
# Builds OpenTTD-3D for a Mac with Apple Silicon. Result: build/v2/OpenTTD-3D.app
# Needs Xcode command line tools, CMake and Node.js. The first build takes a while, the engine is built too.
set -euo pipefail
cd "$(dirname "$0")"
ROOT=$PWD; B=$ROOT/build; OUT=$B/mac; LIBS=$B/libs; JOBS=$(sysctl -n hw.ncpu)
for tool in cmake node xcrun make; do command -v $tool >/dev/null || { echo "Missing: $tool"; exit 1; }; done
[ "$(uname -m)" = arm64 ] || { echo "Apple Silicon only"; exit 1; }

echo "== Data"
mkdir -p "$B/deps" "$B/stage0-baseset" "$B/v2/W38-004" "$B/v2/W43-003" "$LIBS"
cp -R deps/world3d-artifacts "$B/"; cp -R deps/opengfx-8.0 "$B/stage0-baseset/"
cp deps/opengfx-reference.tar.gz "$B/v2/W43-003/"; cp deps/libpng-1.6.58.tar.xz "$B/v2/W38-004/"
C=assets/world3d/v2/catalog
[ -f $C/catalog.pack ] || tar xf $C/catalog.pack.tar.xz -C $C
mkdir -p $C/hires
for name in catalog-hires.pack catalog-hires-2x.tex catalog-hires-15x.tex; do # The 32-bit textures, about 500 MB unpacked.
	[ -f $C/hires/$name ] || [ ! -f $C/$name.tar.xz ] || tar xf $C/$name.tar.xz -C $C/hires
done
[ -f "$B/deps/rapidjson-v1.1.0.tar.gz" ] || cp deps/rapidjson-v1.1.0.tar.gz "$B/deps/"
node tools/world3d/world3d-deps.mjs --bootstrap --archive-dir build/deps >/dev/null # Downloads OGRE-Next and checks both.

echo "== Small libraries"
FLAGS="-arch arm64 -mmacosx-version-min=13.0"
tar xf deps/libpng-1.6.58.tar.xz -C "$B/v2/W38-004"
for name in libpng-1.6.58 xz-5.8.3 lzo-2.10; do
	[ -f "$LIBS/$name.done" ] && continue
	tar xf deps/$name.tar.* -C "$LIBS"
	extra=(); [ $name = xz-5.8.3 ] && extra=(--disable-xz --disable-xzdec --disable-lzmadec --disable-lzmainfo --disable-scripts --disable-doc --disable-nls)
	(cd "$LIBS/$name" && CFLAGS="-O2 $FLAGS" LDFLAGS="$FLAGS" ./configure --prefix="$LIBS/prefix" --disable-shared --enable-static ${extra[@]+"${extra[@]}"} && make -j$JOBS && make install) > "$LIBS/$name.log" 2>&1 || { tail -20 "$LIBS/$name.log"; exit 1; }
	touch "$LIBS/$name.done"
done

echo "== Game"
P=$LIBS/prefix; off=()
for name in Allegro Fluidsynth Freetype Fontconfig Harfbuzz ICU SDL2 Ogg Opus OpusFile Soxr; do off+=("-DCMAKE_DISABLE_FIND_PACKAGE_$name=ON"); done
cmake -S . -B "$OUT" -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0 \
	-DWITH_WORLD3D=ON -DWITH_WORLD3D_ENGINE=ON -DWORLD3D_CACHE_PROFILE=release -DOPTION_USE_ASSERTS=ON \
	-DWORLD3D_OPENGFX_SOURCE_DIR="$B/stage0-baseset/opengfx-8.0" -DWORLD3D_DEPENDENCY_ARCHIVE_DIR="$B/deps" \
	-DPERSONAL_DIR:STRING="Library/Application Support/OpenTTD-Voxel-M1" \
	-DPNG_PNG_INCLUDE_DIR="$P/include" -DPNG_LIBRARY_RELEASE="$P/lib/libpng16.a" \
	-DLIBLZMA_INCLUDE_DIR="$P/include" -DLIBLZMA_LIBRARY_RELEASE="$P/lib/liblzma.a" \
	-DLZO_INCLUDE_DIR="$P/include" -DLZO_LIBRARY="$P/lib/liblzo2.a" "${off[@]}" > "$B/mac-configure.log" 2>&1 || { tail -30 "$B/mac-configure.log"; exit 1; }
cmake --build "$OUT" --target openttd world3d_candidate_bridge -j $JOBS > "$B/mac-build.log" 2>&1 || { grep -m5 -A5 "error:" "$B/mac-build.log" || tail -30 "$B/mac-build.log"; exit 1; }

echo "== App"
R=$B/v2/runtime.app/Contents; rm -rf "$B/v2/runtime.app" "$B/v2/OpenTTD-3D.app"
mkdir -p "$R/Frameworks" "$R/Resources/World3D" "$R/Resources/Media"; echo '<plist version="1.0"><dict/></plist>' > "$R/Info.plist"
for name in Ogre OgreHlmsPbs OgreHlmsUnlit RenderSystem_Metal; do cp -R "$OUT/world3d-backend/install/lib/Release/$name.framework" "$R/Frameworks/"; done
cp -R "$(dirname "$(find "$OUT/world3d-backend/media" -type d -name Hlms | head -1)")/Hlms" "$R/Resources/Media/"
find "$B/world3d-artifacts" -type f -name 'hlms*' -exec cp {} "$R/Resources/World3D/" \;
cp "$OUT/world3d/hlms-cache-manifest-v1.txt" "$R/Resources/World3D/"
chmod -R u+w "$B/v2/runtime.app"
node tools/world3d/package-v2-app.mjs --runtime "$B/v2/runtime.app" --build "$OUT" --output "$B/v2/OpenTTD-3D.app" --frontend original-ui-voxel-world > "$B/mac-package.log"
echo "Done: build/v2/OpenTTD-3D.app"
