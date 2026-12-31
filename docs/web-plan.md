# AstroMenace: web build, touch controls, performance, browser saves

## Context

AstroMenace is a desktop OpenGL 1.x/2.x game. The 2023 `emscripten` branch (one commit) runs in a browser only with `-sASYNCIFY`, prebuilt gl4es/GLU/alut libraries, a hand-typed link command, a 116 MB data file and saving switched off. Goal: a branch `web`, based on `master`, that

- builds reproducibly for the web with a real Emscripten main loop and no ASYNCIFY,
- is playable on phones with touch controls, on a page adapted from Cro-Mag Rally,
- keeps settings and pilot profiles in `localStorage`,
- runs faster on native and web, while native behaviour stays the same.

**Your decisions:** lossless assets first; D-pad plus drag steering; page adapted from Cro-Mag Rally instead of Breeze 2K.

**Reused from the `emscripten` branch:** `-O3`, LTO, closure, Emscripten's SDL2/FreeType ports, windowed by default, skipping the legacy `glHint` calls.
**Dropped:** ASYNCIFY, gl4es, binary libraries, the commented-out `REQUIRED` checks and the disabled config loading.

## Step 0: branch

Create `web` from `master` and commit this plan as `docs/web-plan.md`. One commit per step below. Nothing is pushed unless you ask.

## Step 1: build system

- `CMakeLists.txt`: add an `IF(EMSCRIPTEN)` branch next to the MinGW one. Native dependency checks stay `REQUIRED`. Ports: SDL2, FreeType, Ogg, Vorbis, plus `-lopenal`. Link with WebGL2, memory growth, `-sENVIRONMENT=web`, closure, `-O3 -flto`; no `-fsanitize` in normal web builds.
- Native: default to `Release` when no build type is given. Today a plain `cmake ..` compiles without optimisation.
- New `web/build.sh`: sources `~/git/vendor/emsdk` (6.0.12, overridable through `EMSDK`), builds the native binary, runs its existing `--pack` option to make `gamedata.vfs`, gzips that, then builds the web target into `build-web/dist`.
- `src/core/audio/`: freealut is used only to load WAV files. On web, replace `alutCreateBufferFromFileImage` with `SDL_LoadWAV_RW` + `alBufferData`; native keeps alut.
- `src/core/platform/open_url.cpp`: use `window.open` on web instead of `fork`/`xdg-open`.

## Step 2: main loop without ASYNCIFY

Blocking spots found: `Loop()` and its `SDL_WaitEvent` pause, the `goto RecreateWindow` in `main()`, the logo animation, and asset loading (`SDL_Delay`, one long loop).

- `src/main.cpp`: split `main()` into init, `Frame()`, window teardown and shutdown, driven by a phase: `Logo → Loading → Running → Recreate/Quit`. Native calls `Frame()` in a `while` loop; web passes it to `emscripten_set_main_loop` (requestAnimationFrame).
- `src/assets/loading.cpp`: the logo becomes one draw per frame. The three `ForEach…AssetLoad()` functions (`audio.cpp`, `model3d.cpp`, `texture.cpp`) become "load the next asset" steps, run on a time budget of about 12 ms per frame on web. Native keeps its current loading behaviour.
- Pause: on web, `Frame()` returns early while unfocused. Time threads pause once on entry and resume once on exit.
- Set the swap interval only after the main loop exists. "Quit" on web saves and shows an end screen.

## Step 3: rendering through a small in-tree GLES shim

**Recommendation: write a shim for exactly what this game uses, on WebGL2, instead of gl4es.** Nearly all GL calls already sit in `src/core/graphics/gl_*.cpp`, and only about 40 fixed-function entry points are needed. WebGL2 natively covers what the game also wants: 32-bit indices, VAOs, multisampled framebuffers, depth-compare textures and non-power-of-two textures. Emscripten's own `LEGACY_GL_EMULATION` is not a good fit for the game's custom shaders.

New `src/core/graphics/gles/` (web only):

- matrix stacks (projection, modelview, texture units) with `gluPerspective`/`gluLookAt`/`glOrtho` equivalents;
- `glPushAttrib(GL_ENABLE_BIT)`, colour, material and light state, uploaded only when changed;
- client arrays (2D, text, particles) streamed through a ring buffer; models keep their VBO/VAO;
- one generated shader family for fixed-function drawing: texture × colour, `ADD` and `DECAL` texture modes, alpha test;
- `extensions.cpp` points the `pfn_gl*` pointers straight at the shim or ES3 functions.

Also:

- ES 3.00 versions of the four shader pairs in `web/glsl/`. `vw_fopen` already falls back to the normal file system, so native `gamedata.vfs` is unchanged.
- `gl_fbo.cpp`: sized formats (`RGBA8`, `DEPTH_COMPONENT24`) and nearest-filter resolve on web.
- GLSL stays always on for web and its toggle is hidden, so fixed-function lighting is not needed. The shim logs any unsupported state in debug builds.

## Step 4: page, data loading and canvas

Adapt the page of [Cro-Mag Rally](https://midzer.de/wasm/cromagrally/) (`index.html`, `page.js`, `touch.js`) into `web/`, with the same structure and look:

- **Start screen:** title "AstroMenace", a Play button (also unlocks audio), a resolution choice, and this small print:
  - "about 60 MB download" (final figure taken from the build)
  - "Move: mouse or arrow keys · Fire: left mouse button or Ctrl · Secondary fire: right mouse button or Space · Menu: Escape"
  - "You can change the controls in the options. Gamepads work, too." (the gamepad part only stays if it passes testing)
  - "© 2006-2025 Mikhail Kurinnoi, Viewizard · [Original game](https://github.com/viewizard/astromenace) · [Web port](https://github.com/midzer/astromenace/tree/web) · GPL-3.0-or-later; 3D models by Max Shelekhov, 3drt.com, CC BY-SA 4.0"
  - The web port link must be public when the page goes live, because the GPL requires offering the matching source. The `licenses/` texts ship with the page.
- **Loading and errors:** progress text, Retry after a failed download, Reload after a crash or lost graphics context, "Thanks for playing!" after quitting, and a message for browsers without WebGL2.
- **Data:** reuse its `download()` and `gunzip()`. One `gamedata.vfs.gz` replaces its packs; `gunzip()` already copes with servers that unpack the file themselves, so any static host works. About 60 MB instead of 109 MB, kept in the Cache API under a content hash.
- **Also kept:** fullscreen button with landscape lock, hiding the button and cursor when idle, suspending audio in hidden tabs, resuming it on touch (iOS).
- **Not needed:** per-track downloads and the MP3 music player. AstroMenace plays its own Ogg music through OpenAL.
- **Canvas:** the game only supports 5:4 to 16:9, so unlike Cro-Mag Rally the canvas does not follow the window. It renders at a fixed 16:9 size set by the resolution choice (default 1280×720 on phones, up to 1920×1080 on desktop) and is scaled to fit with black bars. Rotating or resizing never reloads assets. The game's own resolution option is hidden on web.

## Step 5: touch controls

Adapt Cro-Mag Rally's `touch.js`: per-finger tracking, sliding between keys, hiding when a real keyboard is used, separate menu and in-game layouts.

- **In a mission, left:** D-pad in its arrow-key style, with diagonals. This replaces its steering pad, following your D-pad plus drag choice. **Right:** a large FIRE, a smaller SECOND, and pause at the top centre. Over the picture in landscape, below it in portrait.
- **In menus:** no keys. AstroMenace's menus are mouse-driven, so plain taps work through SDL's touch-to-mouse events. C++ reports the layout to the page (`setLayout`) when a mission starts, ends or opens its menu.
- The page calls one exported function with a button mask. C++ turns it into `vw_KeyStatusUpdate()` for the player's *configured* keys, so remapped controls work. Pause sends Escape.
- **Drag:** a finger on the game view uses the existing relative mouse steering in `game_player_ship.cpp`. Reset `LastMouseX/Y` to -1 when a finger lands, so the ship never jumps, and do not let dragging fire weapons.
- **Profile name:** on touch devices, open an HTML text field, because the game's own input needs a keyboard. The result goes into `NewProfileName` with the same width limit.
- The live scripts carry no licence notice. I assume they are yours to reuse and will mark the adapted copies GPL-3.0-or-later like the game; tell me if that is wrong.

## Step 6: saving to localStorage

Both files (`config.xml`, `PilotProfiles_*.data`) are written by `SaveXMLConfigFile()` in `src/config/config.cpp`, and both are plain text.

- New `src/platform/web_storage.cpp`: using Cro-Mag Rally's `readStorage`/`writeStorage` helpers, copy `astromenace.*` keys into the in-memory file system before `LoadXMLConfigFile()`, and copy the files back at the end of `SaveXMLConfigFile()`. The save format does not change.
- `GetConfigPath()` in `src/platform/path.cpp` gets a web path.
- Also save when the page is hidden, since a browser tab never reaches the normal exit. First check that a save during a mission cannot store half-finished mission progress; if it can, save settings only at that point.
- Blocked or full storage must not break the game: warn once and carry on.

## Step 7: performance

Add a `--bench` option (fixed mission, fixed seed, about 20 s, prints average and 95th-percentile frame time). Measure before and after each change, and keep only what helps.

| Candidate | Where | Applies to |
|---|---|---|
| `glGetError()` runs after every uniform and shader switch, forcing a GPU sync. Make it debug-only | `gl_glsl.cpp` | both, likely the largest web gain |
| Viewport and matrices are read back with `glGet*`. Cache them on the CPU | `gl_main.cpp`, `gl_matrix.cpp`, `gl_draw2d.cpp` | both |
| Default Release build, optional LTO | `CMakeLists.txt` | native |
| The light shaders always compute 6 point lights. Pass the active count | `light*.frag` | both |
| Shadows take 64 samples per pixel. Use fewer on web; native look unchanged | `light_shadowmap.frag` | web |
| Uniforms are set again for every object. Skip unchanged values | `object3d.cpp`, shim | both |
| Particle linked lists. Use contiguous storage if profiling shows a cost | `particle_system*.cpp` | both |
| WebAssembly SIMD | build flags | web |

Phone defaults: no shadows, no MSAA, 3 point lights, reduced effects. All stay adjustable in the options menu.

## Verification

Independent checks run in parallel, each with its own browser profile and port, and each kept to about a minute.

1. **Native regression:** Release and Debug (address sanitizer) builds; start, menu, mission, options, window recreation, saved config. Compare screenshots with `master`.
2. **Web:** new `web/test.mjs` drives `thorium-browser` through its DevTools protocol using the installed Node 24, with no extra packages. It fails on console errors, WebGL errors or aborts. Scenarios:
   - load → menu → start a mission, with screenshots compared to native;
   - phone emulation, landscape and portrait: D-pad, fire, drag, pause, profile name entry;
   - create a profile and change an option → reload → both still there; the same with storage blocked;
   - start screen (links, licence, control text), failed download → Retry;
   - hide and show the tab, change the resolution, second visit served from cache.
3. **No ASYNCIFY:** check the link flags, and that no single loading frame blocks for long.
4. **Performance:** `--bench` table for native and Thorium, before and after, on the real GPU.
5. **By hand:** a quick play on a real phone (you), since emulation cannot judge feel, sound or heat.

## Risks

- **Phone memory:** about 109 MB of unpacked data plus textures may be too much for older iPhones. If so, the smaller lossy pack is the follow-up.
- **Visual differences:** the shim must match fixed-function blending, hence the screenshot comparisons.
- **Music:** Ogg decoding runs on the main thread. If it causes stutter, use larger or more buffers.

## Not included

Lossy asset conversion, upstreaming, and deployment to midzer.de.
