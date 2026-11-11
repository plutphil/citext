# Glyph Cache Benchmark Report

## Method

- Font: `/usr/share/fonts/TTF/DejaVuSansMono.ttf`.
- Sizes: 10, 14, 18, 24, 32, 40, 48, 56, 64, and 72 px; five samples per size.
- Rasterization includes FreeType library initialization, font-face loading, setting the pixel size, and rasterizing the 96 ASCII glyphs used by the editor.
- File loading opens and parses a serialized cache containing glyph metrics and the atlas. The same cache file is read repeatedly, so these are warm filesystem-cache timings. Cache writing is outside the load timing.
- Glyph rendering clears a framebuffer and composites six fixed example lines from the loaded glyph atlas. Each sample averages 80 render iterations.
- Cached-frame rendering copies a frame rasterized once from the same glyph cache. It represents unchanged text, color, and background; it does not rerasterize or composite glyphs per frame.
- GL upload reports `glTexImage2D` plus `glFinish`, averaged across 25 uploads after the context and texture are initialized. GL context startup is excluded.
- Values are mean +/- sample standard deviation in milliseconds, except cache size, which is in bytes. Cache reloads were checked against rasterized glyphs by comparing rendered-frame checksums at every size.

## Results

| Font size | Cache bytes | Rasterize (ms) | File load (ms) | Glyph render (ms/frame) | Cached frame copy (ms/frame) | Speedup | GL upload (ms) |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 10 | 20,776 | 0.961 +/- 0.107 | 0.027 +/- 0.012 | 1.078 +/- 0.089 | 0.034 +/- 0.001 | 32.12x | 0.264 +/- 0.259 |
| 14 | 33,064 | 1.006 +/- 0.102 | 0.031 +/- 0.018 | 1.534 +/- 0.301 | 0.043 +/- 0.001 | 35.29x | 0.120 +/- 0.143 |
| 18 | 48,424 | 1.096 +/- 0.098 | 0.031 +/- 0.012 | 1.720 +/- 0.287 | 0.057 +/- 0.001 | 30.27x | 0.175 +/- 0.167 |
| 24 | 77,224 | 1.215 +/- 0.086 | 0.045 +/- 0.029 | 3.432 +/- 1.025 | 0.118 +/- 0.014 | 29.20x | 0.171 +/- 0.184 |
| 32 | 126,376 | 1.523 +/- 0.219 | 0.097 +/- 0.062 | 6.041 +/- 0.552 | 0.423 +/- 0.042 | 14.27x | 0.239 +/- 0.508 |
| 40 | 187,816 | 1.117 +/- 0.272 | 0.066 +/- 0.050 | 4.380 +/- 0.369 | 0.280 +/- 0.020 | 15.66x | 0.257 +/- 0.499 |
| 48 | 261,544 | 0.912 +/- 0.279 | 0.067 +/- 0.052 | 7.350 +/- 0.737 | 0.512 +/- 0.009 | 14.37x | 0.108 +/- 0.132 |
| 56 | 347,560 | 0.896 +/- 0.088 | 0.091 +/- 0.073 | 10.689 +/- 0.467 | 0.704 +/- 0.006 | 15.19x | 0.136 +/- 0.172 |
| 64 | 445,864 | 1.038 +/- 0.092 | 0.121 +/- 0.073 | 13.014 +/- 1.738 | 0.908 +/- 0.005 | 14.32x | 0.141 +/- 0.158 |
| 72 | 556,456 | 1.032 +/- 0.131 | 0.171 +/- 0.104 | 16.879 +/- 2.011 | 1.135 +/- 0.010 | 14.87x | 0.197 +/- 0.230 |

## Takeaways

- At 72 px, warm cache loading averaged 0.171 ms versus 1.032 ms for FreeType initialization and rasterization, about 6.0x faster in this run. The cache occupied about 544 KiB.
- File loading stayed below 0.18 ms across the tested sizes. Rasterization ranged from about 0.9–1.5 ms and did not rise consistently with size; these timings include repeated FreeType and font-face setup in the same process, not a fully cold process launch.
- Reusing a pre-rendered frame was 14–35x faster than clearing and compositing the fixed text on each measured frame. At 72 px, the copy took 1.135 ms versus 16.879 ms for glyph rendering.
- This speedup only applies while the text, font, colors, and background remain unchanged. A full-frame cache consumes `frameWidth * frameHeight * 4` bytes and must be invalidated when any of those inputs change. In an editor, dirty-region rendering or per-line caches may be a better memory/performance tradeoff than caching a whole frame.
- GL upload means were about 0.10–0.22 ms, but their standard deviations were large relative to the means. This run does not establish a reliable font-size trend for upload time.
- This measures a warm, already-valid file cache. A real cache implementation would also need cache-key validation and a rebuild fallback; those costs are not included here.

## Reproduce

```sh
./build/bench glyph-cache /usr/share/fonts/TTF/DejaVuSansMono.ttf 5 10 14 18 24 32 40 48 56 64 72
```