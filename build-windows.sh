#!/bin/bash
# Builds the trial Windows version on a Mac. Result: build/OpenTTD-3D-Windows
# Run build-mac.sh first, its tools and data are used here. Needs MinGW-w64 (brew install mingw-w64).
set -euo pipefail
cd "$(dirname "$0")"
ROOT=$PWD; B=$ROOT/build; W=$B/windows; JOBS=$(sysctl -n hw.ncpu); T=$ROOT/tools/world3d/windows
command -v x86_64-w64-mingw32-g++ >/dev/null || { echo "Missing MinGW-w64: brew install mingw-w64"; exit 1; }
A=$B/v2/OpenTTD-3D.app; [ -d "$A" ] || { echo "Run ./build-mac.sh first"; exit 1; }
mkdir -p "$W"

echo "== Engine"
if [ ! -f "$W/ogre.done" ]; then
	rm -rf "$W/ogre-src"; mkdir "$W/ogre-src"; tar xf "$B/deps/ogre-next-v3.0.0.tar.gz" -C "$W/ogre-src" --strip-components 1
	patch -s -p1 -d "$W/ogre-src" < "$T/ogre-next-3.0.0-mingw.patch"
	cmake -S "$W/ogre-src" -B "$W/ogre-build" -DCMAKE_TOOLCHAIN_FILE="$T/mingw.cmake" -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
		-DOGRE_STATIC=ON -DRapidjson_HOME="$B/mac/world3d-backend/rapidjson-1.1.0" -DOGRE_DEPENDENCIES_DIR= \
		-DOGRE_CONFIG_THREAD_PROVIDER=none -DOGRE_CONFIG_THREADS=0 -DOGRE_CONFIG_ENABLE_STBI=OFF -DOGRE_CONFIG_ENABLE_MESHLOD=OFF -DOGRE_CONFIG_ENABLE_JSON=ON \
		-DOGRE_BUILD_RENDERSYSTEM_D3D11=ON -DOGRE_BUILD_RENDERSYSTEM_GL3PLUS=OFF -DOGRE_BUILD_COMPONENT_HLMS_PBS=ON -DOGRE_BUILD_COMPONENT_HLMS_UNLIT=ON \
		-DOGRE_BUILD_COMPONENT_OVERLAY=OFF -DOGRE_BUILD_COMPONENT_ATMOSPHERE=OFF -DOGRE_BUILD_COMPONENT_PLANAR_REFLECTIONS=OFF -DOGRE_BUILD_COMPONENT_MESHLODGENERATOR=OFF \
		-DOGRE_BUILD_COMPONENT_PAGING=OFF -DOGRE_BUILD_COMPONENT_VOLUME=OFF -DOGRE_BUILD_COMPONENT_SCENE_FORMAT=OFF -DOGRE_BUILD_PLUGIN_PFX=OFF \
		-DCMAKE_DISABLE_FIND_PACKAGE_Freetype=TRUE -DOGRE_BUILD_SAMPLES2=OFF -DOGRE_BUILD_TESTS=OFF -DOGRE_BUILD_TOOLS=OFF > "$B/windows-ogre.log" 2>&1 || { tail -30 "$B/windows-ogre.log"; exit 1; }
	make -C "$W/ogre-build" -j$JOBS >> "$B/windows-ogre.log" 2>&1 || { grep -m5 "error" "$B/windows-ogre.log"; exit 1; }
	touch "$W/ogre.done"
fi

echo "== zlib"
mkdir -p "$W/zlib"; cp "$T"/zlib/* "$W/zlib/"
(cd "$W/zlib" && x86_64-w64-mingw32-gcc -O2 -DNO_GZIP -c ./*.c && rm -f libz.a && x86_64-w64-mingw32-ar rcs libz.a ./*.o)

echo "== Game"
cmake -S . -B "$W/build" -DCMAKE_TOOLCHAIN_FILE="$T/mingw.cmake" -DCMAKE_BUILD_TYPE=Release -DHOST_BINARY_DIR="$B/mac" -DOPTION_USE_ASSERTS=ON -DCMAKE_EXE_LINKER_FLAGS=-static -DWITH_WORLD3D=ON -DWITH_WORLD3D_ENGINE=ON \
	-DWORLD3D_WINDOWS_OGRE_SOURCE_DIR="$W/ogre-src" -DWORLD3D_WINDOWS_OGRE_BUILD_DIR="$W/ogre-build" -DWORLD3D_WINDOWS_ZLIB_DIR="$W/zlib" \
	-DCMAKE_DISABLE_FIND_PACKAGE_ZLIB=ON -DCMAKE_DISABLE_FIND_PACKAGE_PNG=ON -DCMAKE_DISABLE_FIND_PACKAGE_LibLZMA=ON -DCMAKE_DISABLE_FIND_PACKAGE_LZO=ON > "$B/windows-configure.log" 2>&1 || { tail -30 "$B/windows-configure.log"; exit 1; }
make -C "$W/build" -j$JOBS openttd > "$B/windows-build.log" 2>&1 || { grep -m5 "error:" "$B/windows-build.log"; exit 1; }

echo "== Folder"
P=$B/OpenTTD-3D-Windows; R=$A/Contents/Resources; rm -rf "$P"; mkdir -p "$P/Resources/World3D" "$P/baseset" "$P/lang"
rsync -a --exclude 'hlmsDiskCache*' --exclude 'hlms-*' --exclude package-manifest.json "$R/World3D/" "$P/Resources/World3D/"
for d in baseset lang; do rsync -a "$R/$d/" "$P/$d/"; done
python3 "$T/to-zlib.py" "$R/baseset/opntitle.dat" "$P/baseset/opntitle.dat"
rsync -a bin/ai bin/game "$R/Notices" COPYING.md "$P/"
for g in Common Pbs Unlit; do for s in Any HLSL; do mkdir -p "$P/Resources/Media/Hlms/$g/$s"; rsync -a "$W/ogre-src/Samples/Media/Hlms/$g/$s/" "$P/Resources/Media/Hlms/$g/$s/"; done; done
cp "$W/ogre-src/COPYING" "$P/Notices/OGRE-Next-LICENSE.txt"; head -30 "$W/zlib/zlib.h" > "$P/Notices/zlib-LICENSE.txt"
cp tools/world3d/public/WINDOWS-README.txt "$P/README.txt"; cp "$W/build/openttd.exe" "$P/openttd.exe"; x86_64-w64-mingw32-strip "$P/openttd.exe"
echo "Done: build/OpenTTD-3D-Windows"
