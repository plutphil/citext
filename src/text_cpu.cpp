#include <cairo/cairo-ft.h>
#include <cairo/cairo.h>
#include <ft2build.h>
#include FT_FREETYPE_H

#include <cstring>

#include "common.h"

namespace {

constexpr uint32_t kBg = 0xFFFFFFFFu;
constexpr int kFg = 0x20;

inline void blitGlyph(AppWindow& win, int x, int y, const uint8_t* bm, int bw, int bh, int pitch) {
    for (int r = 0; r < bh; ++r) {
        int py = y + r;
        if (py < 0 || py >= win.h) continue;
        uint32_t* row = win.fb.data() + size_t(py) * win.w;
        for (int c = 0; c < bw; ++c) {
            int a = bm[r * pitch + c];
            int px = x + c;
            if (!a || px < 0 || px >= win.w) continue;
            uint32_t d = row[px];
            uint32_t rr = (kFg * a + ((d >> 16) & 255) * (255 - a)) / 255;
            uint32_t gg = (kFg * a + ((d >> 8) & 255) * (255 - a)) / 255;
            uint32_t bb = (kFg * a + (d & 255) * (255 - a)) / 255;
            row[px] = 0xFF000000u | rr << 16 | gg << 8 | bb;
        }
    }
}

struct FtText : TextRenderer {
    ~FtText() override {
        if (face) FT_Done_Face(face);
        if (lib) FT_Done_FreeType(lib);
    }

    bool initFt(const char* path, int px) {
        if (FT_Init_FreeType(&lib)) return false;
        if (FT_New_Face(lib, path, 0, &face)) return false;
        if (FT_Set_Pixel_Sizes(face, 0, px)) return false;
        ascent = int(face->size->metrics.ascender >> 6);
        lineHeight = int(face->size->metrics.height >> 6);
        return true;
    }

    FT_Library lib = nullptr;
    FT_Face face = nullptr;
    int ascent = 0;
};

// Rasterizes every glyph with FreeType on every draw.
struct FtNoCache : FtText {
    bool init(const char* path, int px, AppWindow&) override { return initFt(path, px); }

    void render(AppWindow& win, const std::vector<std::string>& lines) override {
        std::fill(win.fb.begin(), win.fb.end(), kBg);
        int base = ascent;
        for (const auto& line : lines) {
            int pen = 0;
            for (unsigned char ch : line) {
                if (FT_Load_Char(face, ch, FT_LOAD_RENDER)) continue;
                FT_GlyphSlot g = face->glyph;
                blitGlyph(win, pen + g->bitmap_left, base - g->bitmap_top, g->bitmap.buffer,
                          int(g->bitmap.width), int(g->bitmap.rows), g->bitmap.pitch);
                pen += int(g->advance.x >> 6);
            }
            base += lineHeight;
        }
    }
};

// Rasterizes ASCII glyphs once at init, blits cached bitmaps.
struct FtCache : FtText {
    struct Glyph {
        std::vector<uint8_t> bm;
        int w = 0, h = 0, left = 0, top = 0, adv = 0;
    };

    bool init(const char* path, int px, AppWindow&) override {
        if (!initFt(path, px)) return false;
        for (int c = 32; c < 127; ++c) {
            if (FT_Load_Char(face, c, FT_LOAD_RENDER)) continue;
            FT_GlyphSlot s = face->glyph;
            Glyph& g = glyphs[c];
            g.w = int(s->bitmap.width);
            g.h = int(s->bitmap.rows);
            g.left = s->bitmap_left;
            g.top = s->bitmap_top;
            g.adv = int(s->advance.x >> 6);
            g.bm.resize(size_t(g.w) * g.h);
            for (int r = 0; r < g.h; ++r)
                std::memcpy(&g.bm[size_t(r) * g.w], s->bitmap.buffer + r * s->bitmap.pitch, g.w);
        }
        return true;
    }

    void render(AppWindow& win, const std::vector<std::string>& lines) override {
        std::fill(win.fb.begin(), win.fb.end(), kBg);
        int base = ascent;
        for (const auto& line : lines) {
            int pen = 0;
            for (unsigned char ch : line) {
                if (ch < 32 || ch > 126) continue;
                const Glyph& g = glyphs[ch];
                blitGlyph(win, pen + g.left, base - g.top, g.bm.data(), g.w, g.h, g.w);
                pen += g.adv;
            }
            base += lineHeight;
        }
    }

    Glyph glyphs[128];
};

// Cairo draws text (FreeType face) straight into the framebuffer.
struct CairoText : FtText {
    ~CairoText() override {
        if (cr) cairo_destroy(cr);
        if (surf) cairo_surface_destroy(surf);
    }

    bool init(const char* path, int px, AppWindow& win) override {
        if (!initFt(path, px)) return false;
        surf = cairo_image_surface_create_for_data(reinterpret_cast<unsigned char*>(win.fb.data()),
                                                   CAIRO_FORMAT_RGB24, win.w, win.h, win.w * 4);
        cr = cairo_create(surf);
        cairo_font_face_t* ff = cairo_ft_font_face_create_for_ft_face(face, 0);
        cairo_set_font_face(cr, ff);
        cairo_font_face_destroy(ff);
        cairo_set_font_size(cr, px);
        return cairo_status(cr) == CAIRO_STATUS_SUCCESS;
    }

    void render(AppWindow&, const std::vector<std::string>& lines) override {
        cairo_set_source_rgb(cr, 1, 1, 1);
        cairo_paint(cr);
        cairo_set_source_rgb(cr, kFg / 255.0, kFg / 255.0, kFg / 255.0);
        int base = ascent;
        for (const auto& line : lines) {
            cairo_move_to(cr, 0, base);
            cairo_show_text(cr, line.c_str());
            base += lineHeight;
        }
        cairo_surface_flush(surf);
    }

    cairo_surface_t* surf = nullptr;
    cairo_t* cr = nullptr;
};

}  // namespace

std::unique_ptr<TextRenderer> makeGlAtlasText();
std::unique_ptr<TextRenderer> makeGlPixelText();
std::unique_ptr<TextRenderer> makePixelText(const std::string& name);

std::unique_ptr<TextRenderer> makeText(const std::string& name) {
    if (name == "ft-nocache") return std::make_unique<FtNoCache>();
    if (name == "ft-cache") return std::make_unique<FtCache>();
    if (name == "cairo") return std::make_unique<CairoText>();
    if (name == "gl-atlas") return makeGlAtlasText();
    if (name == "px-gl-atlas") return makeGlPixelText();
    return makePixelText(name);
}
