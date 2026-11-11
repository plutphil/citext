# Editor X11 vs GL Benchmark

## Method

- Each trial starts a fresh `citetext` process and renders `src/editor_render.cpp` in a 1000 x 700 window at the default 22 px font size.
- Three trials per backend; each records 30 forced full redraws after the first frame.
- `startup_ms` is measured from editor construction through the first presented frame. It includes file loading, window initialization, renderer setup, and first draw. `window_init_ms` and `renderer_init_ms` are also reported separately.
- Steady render timings include backend presentation (`XPutImage`/flush for X11 and `glXSwapBuffers` for GL). The per-frame sample distribution is summarized as mean, median, and p95.
- The program captures its own X11 window with `XGetImage` and writes PPM. PNG files below are previews converted from those captures. Startup varies notably across these few trials, so treat these as local measurements, not general backend benchmarks.

## Results

Medians across the three fresh-process trials:

| Metric | X11 software | GL | Comparison |
|---|---:|---:|---:|
| Startup to first presented frame | 130.762 ms | 236.755 ms | X11 was 1.81x faster |
| Window initialization | 1.231 ms | 94.110 ms | X11 was 92.9 ms lower |
| Renderer initialization | 4.116 ms | 112.190 ms | X11 was 108.1 ms lower |
| Steady redraw mean | 92.509 ms | 15.960 ms | GL was 5.80x faster |
| First render call | 128.652 ms | 138.440 ms | X11 was 9.8 ms lower |

The X11 software redraw mean varied from 55.975 to 103.655 ms between trials; GL stayed between 15.944 and 16.054 ms. For this workload, GL clearly wins steady-state rendering, while X11 reached the first presented frame sooner in these runs, largely because GL window/context setup took longer.

The 60-frame in-program screenshots have mean absolute channel error `0.000232151` on a normalized 0–1 scale; the maximum channel difference was `0.00784314` (2/255). The captures look nearly identical, with only small rasterization differences.

## Captures

- [X11 software capture](screenshots/editor-x11.png) and [original PPM](screenshots/editor-x11.ppm)
- [GL capture](screenshots/editor-gl.png) and [original PPM](screenshots/editor-gl.ppm)
- [Difference image](screenshots/editor-diff.png), amplified by the viewer's contrast
- [Per-trial measurements](editor_benchmark_trials.csv)

## Reproduce

The original trials used the former `src/editor_render.cpp` fixture. Its current counterpart is [renderer/document.cpp](renderer/document.cpp); rerunning with the current source will not reproduce the original fixture byte for byte.

```sh
./build/citetext --benchmark x11 --frames 60 --screenshot screenshots/editor-x11.ppm renderer/document.cpp
./build/citetext --benchmark gl --frames 60 --screenshot screenshots/editor-gl.ppm renderer/document.cpp
```