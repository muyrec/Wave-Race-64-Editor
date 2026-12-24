# Wave Race 64 Map Editor

![Sunset Bay in the editor](art/screenshot.png)

## Downloads

- Android: [WR64MapEditor-1.7-Android.apk](downloads/WR64MapEditor-1.7-Android.apk)
- Windows 64-bit: [WR64MapEditor-1.7-Windows-x64.zip](downloads/WR64MapEditor-1.7-Windows-x64.zip)
- Windows 32-bit: [WR64MapEditor-1.7-Windows-x86.zip](downloads/WR64MapEditor-1.7-Windows-x86.zip)

You need your own Wave Race 64 (USA, v1.1) ROM. None is included.

A course editor for **Wave Race 64 (USA, version 1.1 / Rev 1)** for Android and Windows.
You load your own ROM, edit the courses, and save a new `.z64` that runs on emulators and flash carts.

## What you can edit

**Course objects** (every course, every layout):
- Red and yellow buoys, route markers, checkpoints, the start line and Stunt Mode objects
- Move (drag), rotate (heading), change type, add, duplicate, delete and reorder
- Layouts: Championship Normal / Hard / Expert (sets 1–3), single-race Normal / Hard / Expert,
  Stunt Mode, and the game's other alternate layouts. Some layouts are shared by several modes;
  the editor shows which modes use the layout you are editing.
- The order of the objects is the order the game uses for the route.

**Terrain and models** (1-player and 2-player course models):
- Vertex tool: tap a vertex and drag up/down, or type exact X/Y/Z
- Brushes: Raise, Lower, Smooth, Flatten, Paint (vertex colour)
- "Move joined vertices together" keeps seams closed

**Collision** (every course):
- Ground (red): the surfaces riders ride up onto — beaches, slopes, ramps. Drag corners up/down, delete triangles,
  brush **Add ground** over the course model to make it rideable, or **Remove ground**.
- Walls (orange): vertical barriers that stop riders. Drag wall ends, draw new walls, delete, flip the open side.
- **Match terrain edits** moves ground corners that sit on terrain points you changed, so raised or lowered terrain
  feels the way it looks.
- Sunset Bay and Port Blue have a second ("alternate") set used with their Alternate B layouts.
- The collision lookup grids are rebuilt automatically when you save.

**Waves**:
- Wave strength for every course, separately for 1-player and 2-player races (0 = flat calm, up to 80 = very rough).
- The tide: choose which course's water drops on laps 2 and 3 (originally Southern Island) and how far it drops.
- Strength of the roaming swell maker that sends big rolling swells across the course.
- The Time Trial wave options: Calm, Rough and the Random range.
- An animated preview, with a lap picker that shows the tide level on the tide course.

Undo/redo covers every edit. Nothing touches your ROM file: **Save ROM** writes a new file.

## Limits you should know

- Only Wave Race 64 USA v1.1 is supported (the editor tells you if your ROM is a different version).
- Terrain tools change the model you see; collision is separate. Use **Match terrain edits** or **Add ground**
  on the Collision tab so riders feel the change.
- Up to 255 walls per course (a limit of the game's format).
- Terrain edits move existing vertices; they do not add new polygons.
- Object type names (red/yellow buoy, route marker, "group" numbers) come from the game's own type tables.
  The "group" number is the game's internal variant of that object.
- Buoy lists may grow; the editor moves the course data to free space in the ROM when needed.
  Each course has room for at least 2,000 more objects than it already has.

## Controls

The toolbar along the top picks the course and the mode (Objects, Terrain, Collision, Waves); the panel on the right shows
details and tools. **Edit** is off when you start: you can drag around the map and tap things to see their details
without moving anything by accident. Turn **Edit** on to move, add, delete or brush. **3D** switches between the
top-down map and the 3D view. **Water** shows or hides the water surface. **Exit** closes the editor (it asks first if you have unsaved changes).

| | Touch (Android) | Mouse (Windows) |
|---|---|---|
| Move the map | one finger | left-drag (or middle-drag) |
| Move the selected thing (Edit on) | one finger on it | left-drag on it |
| Turn and tilt the 3D view | Turn view tool + one finger | right-drag |
| Zoom | pinch | wheel |
| Turn | two-finger twist | right-drag |

Keyboard (Windows): E toggles Edit, W toggles water, Ctrl+Z undo, Ctrl+Y redo, Ctrl+S save, Delete removes the selected object (in Edit), T toggles the 3D view.
You can also drag a ROM file onto the window.

## Building

Source layout: `core/` (ROM model, MIO0, saving), `app/` (UI, rendering, platform code), `android/` (Android app), `third_party/` (SDL2, Dear ImGui).

**Windows** (cross-compile from Linux with MinGW-w64, or with MSYS2 on Windows):

```
cmake -B build-win -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-x86_64.cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build-win -j
```

Use `cmake/mingw-w64-i686.cmake` for the 32-bit build. The program is a single static `.exe` that runs on Windows 7, 8.1, 10 and 11 (OpenGL 2.1 required).

**Android** (needs Android SDK platform 34, build-tools 35, NDK 26.3, JDK 17+):

```
cd android
WR64_KEYSTORE=/path/to/release.keystore WR64_KEYSTORE_PASS=... ./build_apk.sh
```

`build_apk.sh` builds the APK with the plain SDK tools (no Gradle download needed). A Gradle setup is also included.

**Linux** (for development): `cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j`, then run with `WR64_ROM=path/to/rom.z64 ./build/WR64MapEditor`.

## License

Copyright (c) 2026 Muyrec. Released under the MIT License (see `LICENSE`).
Third-party components are listed in `THIRD_PARTY_NOTICES.md`.
This project contains no Nintendo code or data; you need your own ROM. Not affiliated with Nintendo.
