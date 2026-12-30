<p align="center">
  <img src="docs/title.jpg" alt="Camisado title screen" width="100%">
</p>

<h1 align="center">tofu + camisado</h1>

<p align="center">
  <b>tofu</b> is a hybrid Metal renderer in C++20. <b>Camisado</b> is the survival horror demo that runs on it.<br>
  Pre-rendered rooms, live 3D characters, fixed cameras, tank controls. No game engine.
</p>

<p align="center">
  <img src="https://img.shields.io/badge/C%2B%2B20-c8142e?style=flat-square" alt="C++20">
  <img src="https://img.shields.io/badge/Metal-111014?style=flat-square" alt="Metal">
  <img src="https://img.shields.io/badge/macOS_14%2B-111014?style=flat-square" alt="macOS 14+">
  <img src="https://img.shields.io/badge/Apple_Silicon-111014?style=flat-square" alt="Apple Silicon">
</p>

<p align="center">
  <a href="https://github.com/pkpkachuu/tofu/releases/latest"><b>Download</b></a> ·
  <a href="#the-trick">The trick</a> ·
  <a href="#architecture">Architecture</a> ·
  <a href="#build">Build</a> ·
  <a href="CREDITS.md">Credits</a>
</p>

---

Resident Evil (2002) got film quality rooms out of a GameCube by not rendering them. The room is a picture, and only the characters are 3D. tofu does the same thing on a modern GPU API, so a fanless laptop can show a fully lit hospital and spend almost none of its frame on it.

| Measured | |
|---|---|
| **Frame rate** | 60 fps, locked to the display |
| **GPU time** | 1.8 ms of a 16.7 ms frame |
| **Resolution** | 2940 x 1658 |
| **Room data** | 148 MB of raw exports, packed to 23 MB in the app |
| **Worst depth error after packing** | 0.96 mm, checked on every pixel of all 9 room exports |

<sub>Frame numbers from the Metal HUD on an M4 MacBook Air with Low Power Mode on.</sub>

## The trick

A flat picture has no depth, so a character drawn on top of it would float over the furniture. Every room is exported from Blender twice: once as colour, once as the distance from the camera to every pixel.

| Picture | Depth | Walkable floor |
|:---:|:---:|:---:|
| ![Room 101](docs/picture.jpg) | ![Depth of Room 101](docs/depth.jpg) | ![Collision grid of Room 101](docs/collision.png) |
| what the player sees | what the depth buffer sees | what the character can stand on |

**1. Prefill.** One fullscreen triangle draws the picture and also writes the room's depth into the hardware depth buffer. Blender gives distance in metres and the GPU wants reverse Z, so the fragment shader converts it:

```
z = near * (far - d) / (d * (far - near))
```

**2. Draw the characters.** They use the same camera that took the picture, with a normal depth test. The GPU then hides whatever is behind the bed, per pixel, with no masks and no sorting.

**3. Reuse the depth.** The same map is unprojected back into world space to find the floor and everything standing on it. That gives a 10 cm collision grid, cleaned up by hand where the camera couldn't see.

## Architecture

### From Blender to the screen

```mermaid
flowchart TB
    B[Blender scene]
    B --> C[picture and camera]
    B --> D[depth map]
    D --> W[collision grid]
    G[glTF models and clips] --> S
    C --> P[1. prefill<br>colour + depth]
    D --> P
    W --> M[movement, combat, AI]
    M --> S[2. skinned characters<br>depth tested]
    P --> S
    S --> T[3. text and menus]
    T --> X[screen]
```

### One frame

```mermaid
sequenceDiagram
    participant G as Game
    participant C as CPU render
    participant M as Metal
    Note over G,M: a semaphore keeps at most 3 frames in flight
    G->>G: story, movement, combat, AI
    G->>C: positions and clips
    C->>C: sample clips, crossfade, build bone palettes
    C->>M: palettes for this frame's slot
    M->>M: prefill, colour + depth
    M->>M: characters, depth test greater
    M->>M: text and menus, alpha blended
    M-->>C: finished, slot is free again
```

### How the pieces fit

```mermaid
flowchart TB
    main[main.cpp<br>window, frame loop, input]
    subgraph render [Renderer]
        room[room + packed<br>pictures, depth, cameras]
        chr[character + char_gpu<br>glTF, skinning]
        blend[blend<br>crossfades]
        layers[layers<br>rooms that change]
        text[text + menu<br>UI]
    end
    subgraph game [Game]
        world[game + walkgrid<br>movement, collision]
        fight[combat + gun + boss]
        story[dialogue + beats + stage<br>scenes and triggers]
    end
    audio[audio + sfx<br>mixer]
    main --> render
    main --> game
    game --> blend --> chr
    game --> audio
```

## Under the hood

**Reverse Z.** Depth is `Depth32Float`, cleared to 0 and tested with `greater`. Floats have most of their precision near 0, and reverse Z puts that precision far away, where a normal depth buffer runs out.

**Depth packing.** Raw float depth is about 8 MB per view. Each pixel becomes a 16 bit logarithmic value, split over the two channels of a PNG. Log spacing keeps the error proportional to distance, so it stays small up close, where feet touch the floor.

**Skinning.** glTF skeletons are sorted so parents always come before children, which makes the pose a single forward loop. Weights that don't sum to 1 are fixed on load. Each character has three palette buffers, one per frame in flight, so the CPU never writes bones the GPU is still reading.

**Animation.** Crossfades blend the local translation, rotation and scale of every joint, with slerp for rotations, and build the matrices afterwards. Blending finished matrices would shear the arms. Hits snap in, idles ease in.

**Rooms that change.** When something in a room breaks or lights up, its layers are stacked onto the picture on the CPU, split over threads, and uploaded once. Light is added in linear space. The per frame cost stays zero.

**Cameras.** The hallway has several fixed shots. Each one is scored by how tall the character is in it and how far they are from the edge of the frame. The game cuts when they're about to walk out of the shot, or when another one shows them clearly better.

**Audio.** A small mixer on one SDL callback: random variations per sound, panning from the character's position on screen, a reverb made of four comb and two all-pass filters, and room sound that ducks under speech. Most effects were generated in code.

## Engineering decisions

| Problem | Solution | What it costs |
|---|---|---|
| The CPU writes bones while the GPU may still be reading them | Three bone buffers per character, one per frame in flight. A semaphore stops the CPU from getting more than 3 frames ahead, so a slot is never reused while it's being read | 3x the bone memory, up to 3 frames of queueing |
| Raw depth is too big to ship | 16 bit logarithmic values. Error scales with distance (0.0064% at most), so the worst pixel in the whole game is off by 0.96 mm | Decoded back to 32 bit floats on load, so it saves disk and not GPU memory |
| Depth precision runs out at the far end of a room | Reverse Z on a float buffer, where float precision and perspective cancel out | The depth clear and compare are flipped, which is easy to forget |
| Posing a skeleton means walking a tree | Joints are sorted at load so parents come first. The pose is one forward pass over flat arrays, with no recursion or pointers | Every vertex's joint index is remapped once at load |
| Rooms that change would need extra draws every frame | Layers are stacked once, when something changes | A burst of CPU work at that moment |

**Not optimised yet.** The frame loop still allocates: poses are built in temporary vectors, and room names are strings. It fits easily in the frame today, and it's the first thing I'd change.

## Camisado

<table>
  <tr>
    <td><img src="docs/game_hall.jpg" alt="In game, the main hallway"></td>
    <td><img src="docs/game_office.jpg" alt="In game, the admin office"></td>
  </tr>
</table>

A night shift, a private ward and a hallway that should not be this quiet. One short sitting, scarce ammo, two endings.

### Play it

You need a Mac with Apple Silicon (M1 or newer) on macOS 14 or newer.

1. Get `Camisado.zip` from [Releases](https://github.com/pkpkachuu/tofu/releases/latest), unzip it and open `Camisado.app`.
2. macOS blocks it the first time because it isn't from the App Store. Press **Done**.
3. Open **System Settings > Privacy & Security**, scroll down and press **Open Anyway**.

| Key | |
|---|---|
| `WASD` / arrows | walk and turn |
| `R` | run on or off |
| `F` | use, open, pick up |
| `Space` | aim |
| `A` `D` while aiming | switch target |
| `Enter` | attack, shoot, reload when empty |
| `G` | knife or gun |
| `X` | push |
| `Q` | use a herb |
| `Esc` | pause |

## Build

You need Xcode, CMake, SDL2 and nlohmann-json.

```sh
brew install cmake sdl2 nlohmann-json
git clone https://github.com/pkpkachuu/tofu.git
cd tofu
cmake -S . -B build
cmake --build build
./build/tofu
```

If the shader step can't find `metal`, run `xcodebuild -downloadComponent MetalToolchain` once.

> The character models come from Mixamo and can't be redistributed as files, so they aren't in this repository. The renderer builds without them, but to play the game, use the download.

### Tests

`math_test`, `game_test` and `char_test` are built with everything else.

```sh
./build/math_test && ./build/game_test && ./build/char_test
```

They check that reverse Z maps near to 1 and far to 0, that a rigid inverse round trips, that sliding along walls refuses only the blocked axis, that parents come before children after sorting, that the bind pose gives identity palettes, and that skinned vertices match a separate numpy implementation to within 0.001.

## Where things are

```
shaders/           every shader, in one file
src/core/          math: projection, look-at, transforms
src/room.hpp       room camera, depth, pixel to world and back
src/character.hpp  glTF loading, skeletons, clips
src/char_gpu.hpp   vertex layout, bone palettes, draw calls
src/blend.hpp      crossfades
src/layers.hpp     rooms that change
src/walkgrid.hpp   depth map to collision grid
src/combat.hpp     zombies and hits, all the tuning numbers on top
src/dialogue.hpp   scenes, read from assets/dialogue.json
src/audio.hpp      the mixer
src/main.cpp       window, frame loop, input
exports/           rooms from Blender: picture, depth, camera
```

## Notes

Rooms are built in Blender from models by a lot of talented people. Every one of them is in [CREDITS.md](CREDITS.md). The demo is free and non-commercial.

