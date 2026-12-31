# Performance: web and native

Measured with `astromenace --bench` (on the web: `?arg=--bench`), which plays the start of mission 2 with a fixed seed and a fixed time step, and prints the frame time of 450 frames. 1280x720, no VSync, Radeon HD 5670, Linux, Thorium 159. Average per frame:

| Settings | Web, first working version | Web now | Native now |
|---|---|---|---|
| Low: no shadows, no MSAA, 3 point lights (phone default is similar) | 23.8 ms (42 fps) | 2.4 ms (410 fps) | 1.8 ms (545 fps) |
| Middle: shadows, no MSAA, 4 point lights | 36.0 ms (28 fps) | 7.2 ms (140 fps) | - |
| High: shadows, 2x MSAA, 4 point lights | 35.2 ms (28 fps) | 7.4 ms (136 fps) | 7.2 ms (139 fps) |

While loading, the browser is never blocked for longer than about 0.12 s.

## What helped

- **`glGetError()` only in debug builds** for calls made per object. In a browser each one waits for the GPU process: this was nearly all of the web's cost. No measurable change on native.
- **`Release` as the default build type.** A plain `cmake ..` used to build without any optimization: 6.8 ms instead of 1.8 ms on low settings.

The web's shaders also take 16 instead of 64 shadow samples per pixel (covering the same area with the help of linear filtering) and skip unused point lights. That was so from the start, so its share wasn't measured.

## What didn't help, and was left out

- WebAssembly SIMD: 2.44 ms with and without it.
- Link-time optimization on native: about 1%, within the noise.

## Not tried

- Passing the number of active point lights to the shaders of the native version, caching viewport and matrices on the CPU (the web version does this already), and contiguous storage for particles. On high settings the native version is limited by the GPU.
