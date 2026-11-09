#define GL_GLEXT_PROTOTYPES
#include <GL/gl.h>
#include <ft2build.h>
#include FT_FREETYPE_H

#include <algorithm>

#include "common.h"
#include "pixelfont.h"

namespace {

// Monospace ASCII glyph atlas (GL_ALPHA), drawn as one batched quad array per frame.
struct GlAtlasText : TextRenderer {
    static constexpr int kCols = 16, kRows = 6;

    ~GlAtlasText() override {
        if (tex) glDeleteTextures(1, &tex);
    }

    bool needsGL() const override { return true; }

    bool init(const char* path, int px, AppWindow& win) override {
        if (!win.hasGL()) return false;
        FT_Library lib;
        FT_Face face;
        if (FT_Init_FreeType(&lib)) return false;
        if (FT_New_Face(lib, path, 0, &face) || FT_Set_Pixel_Sizes(face, 0, px)) return false;
        int ascent = int(face->size->metrics.ascender >> 6);
        lineHeight = int(face->size->metrics.height >> 6);
        FT_Load_Char(face, 'M', FT_LOAD_DEFAULT);
        cw = int(face->glyph->advance.x >> 6);
        ch = lineHeight;
        qw = cw;
        qh = ch;
        texW = kCols * cw;
        texH = kRows * ch;
        std::vector<uint8_t> atlas(size_t(texW) * texH, 0);
        for (int c = 32; c < 128; ++c) {
            if (FT_Load_Char(face, c, FT_LOAD_RENDER)) continue;
            FT_GlyphSlot g = face->glyph;
            int idx = c - 32;
            int ox = (idx % kCols) * cw, oy = (idx / kCols) * ch;
            for (int r = 0; r < int(g->bitmap.rows); ++r) {
                int y = ascent - g->bitmap_top + r;
                if (y < 0 || y >= ch) continue;
                for (int col = 0; col < int(g->bitmap.width); ++col) {
                    int x = g->bitmap_left + col;
                    if (x < 0 || x >= cw) continue;
                    atlas[size_t(oy + y) * texW + ox + x] = g->bitmap.buffer[r * g->bitmap.pitch + col];
                }
            }
        }
        FT_Done_Face(face);
        FT_Done_FreeType(lib);

        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, texW, texH, 0, GL_ALPHA, GL_UNSIGNED_BYTE, atlas.data());
        return glGetError() == GL_NO_ERROR;
    }

    void render(AppWindow& win, const std::vector<std::string>& lines) override {
        verts.clear();
        float y = 0;
        for (const auto& line : lines) {
            float x = 0;
            for (unsigned char c : line) {
                if (c >= 32 && c < 128 && c != ' ') {
                    int idx = c - 32;
                    float u0 = float((idx % kCols) * cw) / texW, v0 = float((idx / kCols) * ch) / texH;
                    float u1 = u0 + float(cw) / texW, v1 = v0 + float(ch) / texH;
                    const float q[16] = {x, y, u0, v0, x + qw, y, u1, v0, x + qw, y + qh, u1, v1, x, y + qh, u0, v1};
                    verts.insert(verts.end(), q, q + 16);
                }
                x += float(qw);
            }
            y += float(qh);
        }

        glViewport(0, 0, win.w, win.h);
        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        glOrtho(0, win.w, win.h, 0, -1, 1);
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
        glClearColor(1, 1, 1, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, tex);
        glColor4f(0.125f, 0.125f, 0.125f, 1.f);
        glEnableClientState(GL_VERTEX_ARRAY);
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        glVertexPointer(2, GL_FLOAT, 4 * sizeof(float), verts.data());
        glTexCoordPointer(2, GL_FLOAT, 4 * sizeof(float), verts.data() + 2);
        glDrawArrays(GL_QUADS, 0, GLsizei(verts.size() / 4));
        glDisableClientState(GL_VERTEX_ARRAY);
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    }

    GLuint tex = 0;
    int cw = 0, ch = 0, qw = 0, qh = 0, texW = 0, texH = 0;  // cell size in atlas, quad size on screen
    std::vector<float> verts;
};

// Atlas built from the in-code 8x8 bitmap font, magnified with GL_NEAREST.
struct GlPixelText : GlAtlasText {
    bool init(const char*, int scale, AppWindow& win) override {
        if (!win.hasGL()) return false;
        cw = ch = 8;
        qw = qh = 8 * scale;
        lineHeight = qh;
        texW = kCols * cw;
        texH = kRows * ch;
        std::vector<uint8_t> atlas(size_t(texW) * texH, 0);
        for (int g = 0; g < 95; ++g)
            for (int y = 0; y < 8; ++y)
                for (int x = 0; x < 8; ++x)
                    if (kFont8x8[g][y] >> x & 1) atlas[size_t((g / kCols) * 8 + y) * texW + (g % kCols) * 8 + x] = 255;
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, texW, texH, 0, GL_ALPHA, GL_UNSIGNED_BYTE, atlas.data());
        return glGetError() == GL_NO_ERROR;
    }
};

}  // namespace

std::unique_ptr<TextRenderer> makeGlAtlasText() { return std::make_unique<GlAtlasText>(); }
std::unique_ptr<TextRenderer> makeGlPixelText() { return std::make_unique<GlPixelText>(); }
