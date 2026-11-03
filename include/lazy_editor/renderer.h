#pragma once

#include <vector>

struct Glyph {
    float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
    int width = 0, height = 0, left = 0, top = 0, advance = 0;
    std::vector<unsigned char> coverage;
};

enum class RendererBackend {
    Software,
    OpenGL
};