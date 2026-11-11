#pragma once

#include <cstdint>
#include <vector>

struct GlyphRun {
    uint16_t y = 0;
    uint16_t xStart = 0;
    uint16_t xEnd = 0;
};

struct Glyph {
    float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
    int width = 0, height = 0, left = 0, top = 0, advance = 0;
    std::vector<unsigned char> coverage;
    std::vector<GlyphRun> visibleRuns;
};

enum class RendererBackend {
    Software,
    OpenGL
};