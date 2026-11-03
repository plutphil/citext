# Text Rendering Benchmark Report

## Method

- 10 fresh-process trials per supported window/renderer combination; 30 measured frames per trial.
- Window size: 1200 x 800 pixels.
- TTF: `/usr/share/fonts/TTF/DejaVuSansMono.ttf`, 14 px.
- Pixel font: in-code 8x8 bitmap font, scale 2.
- Startup = window initialization + renderer/font initialization.
- Render = mean CPU/GPU draw time per frame, excluding presentation.
- Startup + render = startup + mean render time for one frame; it is not a full application lifetime estimate.
- Values below are arithmetic mean +/- sample standard deviation (`N-1`), in milliseconds. There were 10 successful samples per listed combination.
- Raw per-trial samples, including first-frame and presentation timings, are in [`benchmark_raw.csv`](benchmark_raw.csv).

## TTF Font

| Window | Renderer | Startup (ms) | Render/frame (ms) | Startup + render (ms) |
|---|---|---:|---:|---:|
| SDL surface | FreeType, no glyph cache | 196.06 +/- 89.69 | 21.744 +/- 6.753 | 217.81 +/- 95.39 |
| SDL surface | FreeType glyph cache | 131.00 +/- 32.15 | 4.040 +/- 0.196 | 135.04 +/- 32.11 |
| SDL surface | Cairo | 100.56 +/- 17.40 | 2.458 +/- 0.203 | 103.02 +/- 17.44 |
| SDL renderer | FreeType, no glyph cache | 94.23 +/- 5.80 | 15.567 +/- 0.334 | 109.80 +/- 5.89 |
| SDL renderer | FreeType glyph cache | 91.93 +/- 3.23 | 4.157 +/- 0.207 | 96.08 +/- 3.20 |
| SDL renderer | Cairo | 89.52 +/- 3.84 | 2.513 +/- 0.281 | 92.03 +/- 3.82 |
| GLFW/OpenGL | FreeType, no glyph cache | 223.72 +/- 87.28 | 15.525 +/- 0.334 | 239.24 +/- 87.33 |
| GLFW/OpenGL | FreeType glyph cache | 192.39 +/- 1.32 | 4.121 +/- 0.397 | 196.51 +/- 1.25 |
| GLFW/OpenGL | Cairo | 193.78 +/- 3.39 | 2.213 +/- 0.108 | 195.99 +/- 3.42 |
| GLFW/OpenGL | GL glyph atlas | 203.62 +/- 19.46 | 0.699 +/- 0.019 | 204.31 +/- 19.44 |
| X11 | FreeType, no glyph cache | 20.86 +/- 14.65 | 15.660 +/- 0.386 | 36.53 +/- 14.89 |
| X11 | FreeType glyph cache | 16.03 +/- 2.02 | 4.021 +/- 0.239 | 20.05 +/- 2.18 |
| X11 | Cairo | 18.03 +/- 4.95 | 2.314 +/- 0.199 | 20.34 +/- 5.01 |

## In-code Pixel Font

| Window | Renderer | Startup (ms) | Render/frame (ms) | Startup + render (ms) |
|---|---|---:|---:|---:|
| SDL surface | Per-bit pixel drawing | 89.58 +/- 6.07 | 3.725 +/- 0.216 | 93.30 +/- 6.06 |
| SDL surface | Pre-expanded glyph cache | 91.65 +/- 3.32 | 2.386 +/- 0.124 | 94.04 +/- 3.40 |
| SDL surface | Row lookup table | 91.24 +/- 2.24 | 2.427 +/- 0.170 | 93.67 +/- 2.25 |
| SDL renderer | Per-bit pixel drawing | 92.85 +/- 8.64 | 3.863 +/- 0.207 | 96.71 +/- 8.70 |
| SDL renderer | Pre-expanded glyph cache | 93.19 +/- 12.53 | 2.383 +/- 0.101 | 95.57 +/- 12.56 |
| SDL renderer | Row lookup table | 90.35 +/- 5.09 | 2.358 +/- 0.068 | 92.70 +/- 5.09 |
| GLFW/OpenGL | Per-bit pixel drawing | 206.05 +/- 23.21 | 3.684 +/- 0.075 | 209.74 +/- 23.25 |
| GLFW/OpenGL | Pre-expanded glyph cache | 198.77 +/- 9.23 | 2.385 +/- 0.079 | 201.16 +/- 9.23 |
| GLFW/OpenGL | Row lookup table | 202.23 +/- 12.22 | 2.321 +/- 0.072 | 204.56 +/- 12.24 |
| GLFW/OpenGL | GL glyph atlas | 207.87 +/- 9.88 | 0.716 +/- 0.044 | 208.58 +/- 9.88 |
| X11 | Per-bit pixel drawing | 14.43 +/- 3.60 | 3.668 +/- 0.171 | 18.09 +/- 3.57 |
| X11 | Pre-expanded glyph cache | 18.26 +/- 12.43 | 2.298 +/- 0.060 | 20.56 +/- 12.45 |
| X11 | Row lookup table | 15.34 +/- 4.38 | 2.289 +/- 0.052 | 17.63 +/- 4.38 |

## Takeaways

- The GL glyph atlas was fastest in steady-state rendering: about 0.70 ms/frame for the TTF atlas and 0.72 ms/frame for the pixel atlas on GLFW.
- Among CPU-backed TTF methods, Cairo was fastest here at about 2.2-2.5 ms/frame. FreeType glyph caching was about 4.0-4.2 ms/frame, while rasterizing every glyph each frame cost about 15.5-21.7 ms/frame.
- Pixel-font row lookup and pre-expanded cache methods were close at about 2.3-2.4 ms/frame; direct per-bit drawing was about 3.7-3.9 ms/frame.
- X11 had the lowest measured startup in this run (roughly 14-21 ms for listed combinations); GLFW startup was around 194-224 ms. SDL surface and FreeType no-cache startup had notably large variability.
- These numbers are specific to this machine, display server, graphics driver, and benchmark workload. The large startup standard deviations indicate cold-start/environment effects; compare repeated runs before making backend decisions.


