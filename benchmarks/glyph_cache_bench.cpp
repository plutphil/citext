#define GL_GLEXT_PROTOTYPES
#include <GLFW/glfw3.h>
#include <ft2build.h>
#include FT_FREETYPE_H

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <numeric>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;
constexpr int kFirstGlyph = 32;
constexpr int kGlyphCount = 96;
constexpr int kAtlasColumns = 16;
constexpr int kAtlasRows = 6;
constexpr int kRenderIterations = 80;
constexpr int kUploadIterations = 25;

struct Glyph {
    int width = 0;
    int height = 0;
    int left = 0;
    int top = 0;
    int advance = 0;
};

struct GlyphSet {
    int pixelSize = 0;
    int ascent = 0;
    int lineHeight = 0;
    int atlasWidth = 0;
    int atlasHeight = 0;
    std::array<Glyph, 128> glyphs{};
    std::vector<unsigned char> atlas;
};

struct CacheHeader {
    char magic[8];
    uint32_t version;
    uint32_t pixelSize;
    uint32_t ascent;
    uint32_t lineHeight;
    uint32_t atlasWidth;
    uint32_t atlasHeight;
    uint64_t fontPathHash;
};

double elapsedMs(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

uint64_t hashFontPath(const char* path) {
    uint64_t hash = 1469598103934665603ull;
    for (const unsigned char* current = reinterpret_cast<const unsigned char*>(path); *current; ++current) {
        hash ^= *current;
        hash *= 1099511628211ull;
    }
    return hash;
}

bool rasterize(const char* fontPath, int pixelSize, GlyphSet& result) {
    FT_Library library = nullptr;
    FT_Face face = nullptr;
    if (FT_Init_FreeType(&library)) return false;
    if (FT_New_Face(library, fontPath, 0, &face) || FT_Set_Pixel_Sizes(face, 0, pixelSize)) {
        if (face) FT_Done_Face(face);
        FT_Done_FreeType(library);
        return false;
    }

    result = {};
    result.pixelSize = pixelSize;
    result.ascent = int(face->size->metrics.ascender >> 6);
    result.lineHeight = std::max(pixelSize + 2, int(face->size->metrics.height >> 6));
    const int cellWidth = pixelSize + 4;
    const int cellHeight = pixelSize + 4;
    result.atlasWidth = kAtlasColumns * cellWidth;
    result.atlasHeight = kAtlasRows * cellHeight;
    result.atlas.assign(size_t(result.atlasWidth) * result.atlasHeight, 0);

    for (int code = kFirstGlyph; code < kFirstGlyph + kGlyphCount; ++code) {
        FT_GlyphSlot slot = face->glyph;
        if (code != 127) {
            if (FT_Load_Char(face, code, FT_LOAD_RENDER)) continue;
            slot = face->glyph;
        }

        Glyph& glyph = result.glyphs[size_t(code)];
        glyph.width = int(slot->bitmap.width);
        glyph.height = int(slot->bitmap.rows);
        glyph.left = slot->bitmap_left;
        glyph.top = slot->bitmap_top;
        glyph.advance = int(slot->advance.x >> 6);
        if (code == 127) {
            glyph.width = std::max(1, pixelSize / 2);
            glyph.height = pixelSize;
            glyph.left = 0;
            glyph.top = result.ascent;
            glyph.advance = glyph.width;
        }

        const int index = code - kFirstGlyph;
        const int cellX = (index % kAtlasColumns) * cellWidth;
        const int cellY = (index / kAtlasColumns) * cellHeight;
        for (int y = 0; y < glyph.height; ++y) {
            unsigned char* destination = result.atlas.data() + size_t(cellY + y) * result.atlasWidth + cellX;
            if (code == 127) {
                std::memset(destination, 255, size_t(glyph.width));
            } else if (slot->bitmap.pitch >= 0) {
                std::memcpy(destination, slot->bitmap.buffer + y * slot->bitmap.pitch, size_t(glyph.width));
            } else {
                std::memcpy(destination, slot->bitmap.buffer + (glyph.height - 1 - y) * -slot->bitmap.pitch,
                            size_t(glyph.width));
            }
        }
    }

    FT_Done_Face(face);
    FT_Done_FreeType(library);
    return true;
}

bool writeCache(const std::filesystem::path& path, const char* fontPath, const GlyphSet& glyphSet) {
    CacheHeader header{{'G', 'L', 'Y', 'P', 'H', '0', '1', '\0'}, 1,
                       uint32_t(glyphSet.pixelSize), uint32_t(glyphSet.ascent), uint32_t(glyphSet.lineHeight),
                       uint32_t(glyphSet.atlasWidth), uint32_t(glyphSet.atlasHeight), hashFontPath(fontPath)};
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) return false;
    output.write(reinterpret_cast<const char*>(&header), sizeof(header));
    for (int code = kFirstGlyph; code < kFirstGlyph + kGlyphCount; ++code) {
        const Glyph& glyph = glyphSet.glyphs[size_t(code)];
        const int32_t metrics[] = {glyph.width, glyph.height, glyph.left, glyph.top, glyph.advance};
        output.write(reinterpret_cast<const char*>(metrics), sizeof(metrics));
    }
    output.write(reinterpret_cast<const char*>(glyphSet.atlas.data()), std::streamsize(glyphSet.atlas.size()));
    return bool(output);
}

bool readCache(const std::filesystem::path& path, const char* fontPath, int expectedSize, GlyphSet& result) {
    std::ifstream input(path, std::ios::binary);
    if (!input) return false;
    CacheHeader header{};
    input.read(reinterpret_cast<char*>(&header), sizeof(header));
    constexpr char expectedMagic[8] = {'G', 'L', 'Y', 'P', 'H', '0', '1', '\0'};
    if (!input || std::memcmp(header.magic, expectedMagic, sizeof(expectedMagic)) != 0 || header.version != 1 ||
        header.pixelSize != uint32_t(expectedSize) || header.fontPathHash != hashFontPath(fontPath) ||
        header.atlasWidth == 0 || header.atlasHeight == 0 ||
        uint64_t(header.atlasWidth) * header.atlasHeight > 64ull * 1024ull * 1024ull) return false;

    result = {};
    result.pixelSize = int(header.pixelSize);
    result.ascent = int(header.ascent);
    result.lineHeight = int(header.lineHeight);
    result.atlasWidth = int(header.atlasWidth);
    result.atlasHeight = int(header.atlasHeight);
    for (int code = kFirstGlyph; code < kFirstGlyph + kGlyphCount; ++code) {
        int32_t metrics[5]{};
        input.read(reinterpret_cast<char*>(metrics), sizeof(metrics));
        if (!input || metrics[0] < 0 || metrics[1] < 0 || metrics[0] > int(header.atlasWidth) ||
            metrics[1] > int(header.atlasHeight)) return false;
        result.glyphs[size_t(code)] = {metrics[0], metrics[1], metrics[2], metrics[3], metrics[4]};
    }
    result.atlas.resize(size_t(result.atlasWidth) * result.atlasHeight);
    input.read(reinterpret_cast<char*>(result.atlas.data()), std::streamsize(result.atlas.size()));
    return bool(input);
}

void drawFixedText(const GlyphSet& glyphSet, std::vector<uint32_t>& framebuffer, int width, int height) {
    std::fill(framebuffer.begin(), framebuffer.end(), 0xFFFFFFFFu);
    constexpr const char* lines[] = {
        "The quick brown fox jumps over the lazy dog. 0123456789",
        "Pack my box with five dozen liquor jugs.",
        "Sphinx of black quartz, judge my vow.",
        "ABCDEFGHIJKLMNOPQRSTUVWXYZ abcdefghijklmnopqrstuvwxyz",
        "0123456789 !@#$%^&*() []{} <>?",
        "Fixed glyph-cache rendering benchmark."};
    const int cellWidth = glyphSet.pixelSize + 4;
    const int cellHeight = glyphSet.pixelSize + 4;
    for (size_t row = 0; row < sizeof(lines) / sizeof(*lines); ++row) {
        int pen = 0;
        const int baseline = glyphSet.ascent + int(row) * glyphSet.lineHeight;
        for (const unsigned char* character = reinterpret_cast<const unsigned char*>(lines[row]); *character;
             ++character) {
            if (*character < kFirstGlyph || *character >= kFirstGlyph + kGlyphCount) continue;
            const Glyph& glyph = glyphSet.glyphs[*character];
            const int index = int(*character) - kFirstGlyph;
            const int sourceX = (index % kAtlasColumns) * cellWidth;
            const int sourceY = (index / kAtlasColumns) * cellHeight;
            const int originX = pen + glyph.left;
            const int originY = baseline - glyph.top;
            for (int y = 0; y < glyph.height; ++y) {
                const int targetY = originY + y;
                if (targetY < 0 || targetY >= height) continue;
                for (int x = 0; x < glyph.width; ++x) {
                    const int targetX = originX + x;
                    if (targetX < 0 || targetX >= width) continue;
                    const unsigned alpha = glyphSet.atlas[size_t(sourceY + y) * glyphSet.atlasWidth + sourceX + x];
                    if (!alpha) continue;
                    uint32_t& pixel = framebuffer[size_t(targetY) * width + targetX];
                    const unsigned red = (pixel >> 16) & 255u;
                    const unsigned green = (pixel >> 8) & 255u;
                    const unsigned blue = pixel & 255u;
                    const unsigned inverse = 255u - alpha;
                    const unsigned outRed = (32u * alpha + red * inverse) / 255u;
                    const unsigned outGreen = (32u * alpha + green * inverse) / 255u;
                    const unsigned outBlue = (32u * alpha + blue * inverse) / 255u;
                    pixel = 0xFF000000u | outRed << 16 | outGreen << 8 | outBlue;
                }
            }
            pen += glyph.advance;
        }
    }
}

void drawCachedTextFrame(const std::vector<uint32_t>& cachedFrame, std::vector<uint32_t>& framebuffer) {
    std::copy(cachedFrame.begin(), cachedFrame.end(), framebuffer.begin());
}

uint64_t checksum(const std::vector<uint32_t>& pixels) {
    return std::accumulate(pixels.begin(), pixels.end(), uint64_t(0),
                           [](uint64_t value, uint32_t pixel) { return value * 131u + pixel; });
}

std::pair<double, double> meanAndSd(const std::vector<double>& values) {
    const double mean = std::accumulate(values.begin(), values.end(), 0.0) / values.size();
    double sumSquares = 0;
    for (double value : values) sumSquares += (value - mean) * (value - mean);
    const double sd = values.size() > 1 ? std::sqrt(sumSquares / (values.size() - 1)) : 0;
    return {mean, sd};
}

bool initializeGl() {
    if (!glfwInit()) return false;
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow* window = glfwCreateWindow(1, 1, "glyph-cache-bench", nullptr, nullptr);
    if (!window) {
        glfwTerminate();
        return false;
    }
    glfwMakeContextCurrent(window);
    glfwSwapInterval(0);
    return true;
}

std::pair<double, double> measureGlUpload(const GlyphSet& glyphSet) {
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, glyphSet.atlasWidth, glyphSet.atlasHeight, 0, GL_ALPHA,
                 GL_UNSIGNED_BYTE, glyphSet.atlas.data());
    glFinish();
    if (glGetError() != GL_NO_ERROR) {
        glDeleteTextures(1, &texture);
        return {-1, 0};
    }

    std::vector<double> samples;
    samples.reserve(kUploadIterations);
    for (int iteration = 0; iteration < kUploadIterations; ++iteration) {
        const auto start = Clock::now();
        glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, glyphSet.atlasWidth, glyphSet.atlasHeight, 0, GL_ALPHA,
                     GL_UNSIGNED_BYTE, glyphSet.atlas.data());
        glFinish();
        samples.push_back(elapsedMs(start));
    }
    glDeleteTextures(1, &texture);
    return meanAndSd(samples);
}

bool hasGlContext() {
    const bool ready = initializeGl();
    return ready;
}

}  // namespace

int runGlyphCacheBenchmark(int argc, char** argv) {
    const char* fontPath = argc > 2 ? argv[2] : "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf";
    if (std::FILE* font = std::fopen(fontPath, "rb")) {
        std::fclose(font);
    } else if (argc <= 2) {
        fontPath = "/usr/share/fonts/TTF/DejaVuSansMono.ttf";
    } else {
        std::fprintf(stderr, "Cannot open font: %s\n", fontPath);
        return 1;
    }

    const int runs = argc > 3 ? std::max(1, std::atoi(argv[3])) : 5;
    std::vector<int> sizes;
    for (int index = 4; index < argc; ++index) {
        const int size = std::atoi(argv[index]);
        if (size < 1 || size > 512) {
            std::fprintf(stderr, "Font sizes must be between 1 and 512 px.\n");
            return 1;
        }
        sizes.push_back(size);
    }
    if (sizes.empty()) sizes = {10, 14, 18, 24, 32};

    const bool glReady = hasGlContext();
    if (!glReady) std::fprintf(stderr, "OpenGL context unavailable; GL upload timings will be n/a.\n");
    const auto cacheDirectory = std::filesystem::temp_directory_path();
    std::printf("Glyph cache benchmark: %s, runs=%d\n", fontPath, runs);
    std::printf("px  cache_bytes  rasterize_ms         file_load_ms         fixed_glyph_ms        cached_frame_ms       speedup  GL_upload_ms\n");

    for (int pixelSize : sizes) {
        std::vector<double> rasterTimes, loadTimes, glyphRenderTimes, cachedFrameTimes;
        GlyphSet firstRasterized;
        for (int run = 0; run < runs; ++run) {
            GlyphSet glyphSet;
            const auto start = Clock::now();
            if (!rasterize(fontPath, pixelSize, glyphSet)) {
                std::fprintf(stderr, "FreeType rasterization failed at %d px.\n", pixelSize);
                if (glReady) glfwTerminate();
                return 1;
            }
            rasterTimes.push_back(elapsedMs(start));
            if (run == 0) firstRasterized = std::move(glyphSet);
        }

        const auto cachePath = cacheDirectory / ("citetext-glyph-cache-bench-" + std::to_string(getpid()) + "-" +
                                                  std::to_string(pixelSize) + ".bin");
        const auto writeStart = Clock::now();
        if (!writeCache(cachePath, fontPath, firstRasterized)) {
            std::fprintf(stderr, "Could not write temporary glyph cache: %s\n", cachePath.c_str());
            if (glReady) glfwTerminate();
            return 1;
        }
        const double cacheWriteMs = elapsedMs(writeStart);

        GlyphSet loadedGlyphs;
        for (int run = 0; run < runs; ++run) {
            GlyphSet glyphSet;
            const auto start = Clock::now();
            if (!readCache(cachePath, fontPath, pixelSize, glyphSet)) {
                std::fprintf(stderr, "Could not read valid glyph cache: %s\n", cachePath.c_str());
                std::filesystem::remove(cachePath);
                if (glReady) glfwTerminate();
                return 1;
            }
            loadTimes.push_back(elapsedMs(start));
            if (run == 0) loadedGlyphs = std::move(glyphSet);
        }

        const int cellWidth = pixelSize + 4;
        const int frameWidth = 60 * cellWidth;
        const int frameHeight = std::max(160, loadedGlyphs.lineHeight * 8);
        std::vector<uint32_t> framebuffer(size_t(frameWidth) * frameHeight);
        std::vector<uint32_t> rasterFrame(framebuffer.size());
        drawFixedText(firstRasterized, rasterFrame, frameWidth, frameHeight);
        drawFixedText(loadedGlyphs, framebuffer, frameWidth, frameHeight);
        if (checksum(rasterFrame) != checksum(framebuffer)) {
            std::fprintf(stderr, "Cache round-trip changed rendered pixels at %d px.\n", pixelSize);
            std::filesystem::remove(cachePath);
            if (glReady) glfwTerminate();
            return 1;
        }
        const std::vector<uint32_t> cachedTextFrame = framebuffer;
        drawCachedTextFrame(cachedTextFrame, rasterFrame);
        if (checksum(rasterFrame) != checksum(framebuffer)) {
            std::fprintf(stderr, "Cached frame changed rendered pixels at %d px.\n", pixelSize);
            std::filesystem::remove(cachePath);
            if (glReady) glfwTerminate();
            return 1;
        }

        for (int run = 0; run < runs; ++run) {
            for (int iteration = 0; iteration < 5; ++iteration) {
                drawFixedText(loadedGlyphs, rasterFrame, frameWidth, frameHeight);
                drawCachedTextFrame(cachedTextFrame, framebuffer);
            }
            const auto start = Clock::now();
            for (int iteration = 0; iteration < kRenderIterations; ++iteration)
                drawFixedText(loadedGlyphs, rasterFrame, frameWidth, frameHeight);
            glyphRenderTimes.push_back(elapsedMs(start) / kRenderIterations);
            const auto cacheStart = Clock::now();
            for (int iteration = 0; iteration < kRenderIterations; ++iteration)
                drawCachedTextFrame(cachedTextFrame, framebuffer);
            cachedFrameTimes.push_back(elapsedMs(cacheStart) / kRenderIterations);
        }

        const auto uploadStats = glReady ? measureGlUpload(loadedGlyphs) : std::pair<double, double>{-1, 0};
        const auto rasterStats = meanAndSd(rasterTimes);
        const auto loadStats = meanAndSd(loadTimes);
        const auto glyphRenderStats = meanAndSd(glyphRenderTimes);
        const auto cachedFrameStats = meanAndSd(cachedFrameTimes);
        const auto cacheBytes = std::filesystem::file_size(cachePath);
        std::printf("%2d  %11llu  %7.3f +/- %-7.3f  %7.3f +/- %-7.3f  %7.3f +/- %-7.3f  %7.3f +/- %-7.3f  %5.2fx  ", pixelSize,
                    static_cast<unsigned long long>(cacheBytes), rasterStats.first, rasterStats.second,
                loadStats.first, loadStats.second, glyphRenderStats.first, glyphRenderStats.second,
                cachedFrameStats.first, cachedFrameStats.second, glyphRenderStats.first / cachedFrameStats.first);
        if (uploadStats.first >= 0) std::printf("%7.3f +/- %-7.3f\n", uploadStats.first, uploadStats.second);
        else std::printf("n/a\n");
        std::printf("   Cache file write (one-time, not included in load): %.3f ms; atlas %d x %d; GL upload is glTexImage2D + glFinish.\n",
                    cacheWriteMs, loadedGlyphs.atlasWidth, loadedGlyphs.atlasHeight);
        std::filesystem::remove(cachePath);
    }

    if (glReady) glfwTerminate();
    return 0;
}