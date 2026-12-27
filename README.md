# OpenTTD-3D

**OpenTTD 16.0 in a real 3D world: same game, same rules, original 2D menus, and a camera you can finally turn.**

![OpenTTD-3D](menu.jpg)

![A town with shadows](screenshot.jpg)

I always wanted to see OpenTTD in 3D. Not a new game that only looks like it... the real one.
So this is OpenTTD with the original interface, and instead of the flat map there is a full 3D world.

Trains, towns, economy, saves, all of that is still OpenTTD. Only the view is different.

## Download and play

| File | What it is |
| --- | --- |
| `download/OpenTTD-3D-Mac.zip` | Mac, original textures, small |
| `download/OpenTTD-3D-Windows.zip` | Windows trial, original textures, small |
| `OpenTTD-3D-Mac-full.zip` on the Releases page | Mac with the 32-bit textures |
| `OpenTTD-3D-Windows-full.zip` on the Releases page | Windows trial with the 32-bit textures |

**Mac:** unpack and open `OpenTTD-3D.app`. The app is not notarized, so macOS will stop it the first time. Go to System Settings > Privacy & Security and choose Open Anyway.

**Windows:** unpack the whole folder and open `openttd.exe`. If Windows shows a warning, choose More info and Run anyway.

## What it is based on

- **[OpenTTD](https://www.openttd.org) 16.0** – the whole game: simulation, economy, map generator, commands, saves, multiplayer code, menus.
- **[OpenGFX](https://github.com/OpenTTD/OpenGFX) 8.0** – the textures. The original look uses the real OpenGFX pixels put on 3D models.
- **[OGRE-Next](https://github.com/OGRECave/ogre-next) 3.0.0** – the 3D engine. Metal on Mac, Direct3D 11 on Windows.
- **Blender** and my own scripts – the models.

## What is in the game

- All four climates, towns, industries, stations, airports, docks, bridges, tunnels, trees and 256 vehicles. 2,373 models together.
- Building, demolishing and clicking works directly on the 3D ground.
- Texture quality: Original, Medium, High, Ultra High. Original is the default, the other three are clean 32-bit textures.
- Shadows: Off, Low (buildings), Medium (+ trains, road vehicles, ships, aircraft), High (everything).
- Water that reflects the sky, ships and buildings. Can be turned off.
- Low-poly clouds, smoke, steam and fire. Clouds can be turned off too.
- Even the name in the menu is a 3D model, standing over the map and casting a shadow on it.

Everything is in the game options, on the Graphics tab.

## What you need

**To play**

- Mac with Apple Silicon, macOS 13 or newer.
- Windows 10 or newer, 64-bit, Direct3D 11. This is only a trial version, see below.
- About 1 GB of free space.

**To build**

- Mac: Xcode command line tools, CMake, Node.js, Python 3.
- Windows version is also built on a Mac, with MinGW-w64.
- Everything else is in `deps/`, only OGRE-Next 3.0.0 (180 MB) is downloaded by the script and checked.

## How it works

1. OpenTTD runs the game as always. It does not know about 3D and nothing in the rules is changed.
2. In every frame the 3D part takes a read-only snapshot of the map: ground, houses, tracks, vehicles.
3. It finds the right model for each thing and the engine draws the world.
4. The original 2D menus and windows are drawn on top.
5. When you click, the 3D part finds what is under the mouse and sends a normal OpenTTD command.

So there is no second simulation. The 3D part only watches.

## What packages are inside

| Package | What it is |
| --- | --- |
| `assets/world3d/v2/catalog/catalog.pack.tar.xz` | All models and original textures. The game reads this one. |
| `assets/world3d/v2/catalog/catalog-hires*.tar.xz` | The 32-bit textures, about 500 MB unpacked. |
| `deps/` | OpenGFX 8.0, small libraries and prepared shader files for the build. |
| `models/` | Blender files and everything the models are made from, one archive in two parts. |
| `download/` | The finished game. |

And in the source:

| Folder | What it is |
| --- | --- |
| `src/` | OpenTTD |
| `src/world3d/` | the 3D part: snapshot, scene, camera, models, clicking |
| `src/video/cocoa/world3d_*` | drawing through OGRE-Next, for both Mac and Windows |
| `web/object-catalog/` | web catalog where I look at the models and choose them |
| `tools/world3d/` | scripts for models, textures, packages and tests |

## Controls

| Action | How |
| --- | --- |
| Move | drag with the middle button, or Shift + W A S D |
| Turn | drag with the right button, or Shift + Q / E |
| Zoom | mouse wheel |
| Build, select | left button, same as in OpenTTD |

## Build it

On a Mac with Apple Silicon:

```sh
./build-mac.sh
```

The game will be in `build/v2/OpenTTD-3D.app`. The first build also builds the engine, on my Mac it takes about three minutes.

The Windows version is built on a Mac too, after the first one:

```sh
brew install mingw-w64
./build-windows.sh
```

The game will be in `build/OpenTTD-3D-Windows`.

To open the model files, put the two parts together first:

```sh
cat models/models-source.tar.xz.part-* | tar xJf -
```

## What does not work yet

I don't want to promise more than there is:

- No names of towns and stations in the 3D world.
- Small views in news and vehicle windows are empty.
- NewGRF is not shown in 3D.
- Multiplayer is there, but not tested in 3D. Very large maps are not tested either.
- Windows was tried only in Wine, never on a real PC. No sound there.
- The Mac app is not notarized, so macOS will complain at the first start.

## License

GPL v2, same as OpenTTD. OpenGFX is GPL v2 as well, OGRE-Next and RapidJSON are MIT.
Details are in [COPYING.md](../../COPYING.md) and [THIRD_PARTY_WORLD3D.md](../../THIRD_PARTY_WORLD3D.md).

This is a fan project. It is not made or supported by the OpenTTD team... so please don't send them bugs from here.

Big thanks to everybody behind OpenTTD, OpenGFX and OGRE. Without them there is nothing to look at.
