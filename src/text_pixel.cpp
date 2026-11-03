#include <algorithm>
#include <cstring>

#include "common.h"
#include "pixelfont.h"

namespace {

constexpr uint32_t kBg = 0xFFFFFFFFu;
constexpr uint32_t kFg = 0xFF202020u;

struct PixelText : TextRenderer {
    bool init(const char*, int scale, AppWindow&) override {
        s = std::max(scale, 1);
        lineHeight = 8 * s;
        return prepare();
    }
    virtual bool prepare() { return true; }
    int s = 1;
};

// Tests every font bit and fills an s*s block per set pixel.
struct PxBits : PixelText {
    void render(AppWindow& win, const std::vector<std::string>& lines) override {
        std::fill(win.fb.begin(), win.fb.end(), kBg);
        int y0 = 0;
        for (const auto& line : lines) {
            int x0 = 0;
            for (unsigned char ch : line) {
                if (x0 + 8 * s > win.w) break;
                if (ch >= 32 && ch < 127) {
                    const uint8_t* g = kFont8x8[ch - 32];
                    for (int r = 0; r < 8; ++r) {
                        uint8_t bits = g[r];
                        if (!bits) continue;
                        for (int c = 0; c < 8; ++c) {
                            if (!(bits >> c & 1)) continue;
                            for (int dy = 0; dy < s; ++dy) {
                                uint32_t* p = win.fb.data() + size_t(y0 + r * s + dy) * win.w + x0 + c * s;
                                for (int dx = 0; dx < s; ++dx) p[dx] = kFg;
                            }
                        }
                    }
                }
                x0 += 8 * s;
            }
            y0 += 8 * s;
            if (y0 + 8 * s > win.h) break;
        }
    }
};

// Pre-expanded opaque ARGB glyphs, copied row by row.
struct PxCache32 : PixelText {
    bool prepare() override {
        int cell = 8 * s;
        pix.assign(size_t(95) * cell * cell, kBg);
        for (int g = 0; g < 95; ++g)
            for (int y = 0; y < cell; ++y)
                for (int x = 0; x < cell; ++x)
                    if (kFont8x8[g][y / s] >> (x / s) & 1) pix[(size_t(g) * cell + y) * cell + x] = kFg;
        return true;
    }

    void render(AppWindow& win, const std::vector<std::string>& lines) override {
        std::fill(win.fb.begin(), win.fb.end(), kBg);
        int cell = 8 * s, y0 = 0;
        for (const auto& line : lines) {
            if (y0 + cell > win.h) break;
            int x0 = 0;
            for (unsigned char ch : line) {
                if (x0 + cell > win.w) break;
                if (ch >= 32 && ch < 127) {
                    const uint32_t* src = &pix[size_t(ch - 32) * cell * cell];
                    for (int y = 0; y < cell; ++y)
                        std::memcpy(win.fb.data() + size_t(y0 + y) * win.w + x0, src + y * cell, cell * 4);
                }
                x0 += cell;
            }
            y0 += cell;
        }
    }

    std::vector<uint32_t> pix;
};

// Expands whole 8-bit font rows via a 256-entry lookup table, then repeats the row vertically.
struct PxRowLut : PixelText {
    bool prepare() override {
        int rw = 8 * s;
        lut.resize(size_t(256) * rw);
        for (int b = 0; b < 256; ++b)
            for (int x = 0; x < rw; ++x) lut[size_t(b) * rw + x] = (b >> (x / s) & 1) ? kFg : kBg;
        return true;
    }

    void render(AppWindow& win, const std::vector<std::string>& lines) override {
        std::fill(win.fb.begin(), win.fb.end(), kBg);
        int cell = 8 * s, y0 = 0;
        for (const auto& line : lines) {
            if (y0 + cell > win.h) break;
            int x0 = 0;
            for (unsigned char ch : line) {
                if (x0 + cell > win.w) break;
                if (ch > 32 && ch < 127) {
                    const uint8_t* g = kFont8x8[ch - 32];
                    for (int r = 0; r < 8; ++r) {
                        uint32_t* dst = win.fb.data() + size_t(y0 + r * s) * win.w + x0;
                        std::memcpy(dst, &lut[size_t(g[r]) * cell], cell * 4);
                        for (int d = 1; d < s; ++d) std::memcpy(dst + size_t(d) * win.w, dst, cell * 4);
                    }
                }
                x0 += cell;
            }
            y0 += cell;
        }
    }

    std::vector<uint32_t> lut;
};

}  // namespace

std::unique_ptr<TextRenderer> makePixelText(const std::string& name) {
    if (name == "px-bits") return std::make_unique<PxBits>();
    if (name == "px-cache32") return std::make_unique<PxCache32>();
    if (name == "px-rowlut") return std::make_unique<PxRowLut>();
    return nullptr;
}
