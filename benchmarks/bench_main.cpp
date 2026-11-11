// Benchmarks window creation and text rendering back-ends for a text editor.
// Driver mode (default) runs every combination in a fresh child process so init
// times include library start-up. Child mode: bench child <win> <text> <frames> <font> <px>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <numeric>

#include "common.h"

int runGlyphCacheBenchmark(int argc, char** argv);

std::unique_ptr<AppWindow> makeSdlWindow(bool accel);
std::unique_ptr<AppWindow> makeGlfwWindow();
std::unique_ptr<AppWindow> makeX11Window();

std::unique_ptr<AppWindow> makeWindow(const std::string& name) {
    if (name == "sdl-surface") return makeSdlWindow(false);
    if (name == "sdl-renderer") return makeSdlWindow(true);
    if (name == "glfw") return makeGlfwWindow();
    if (name == "x11") return makeX11Window();
    return nullptr;
}

using Clock = std::chrono::steady_clock;
static double msSince(Clock::time_point t) {
    return std::chrono::duration<double, std::milli>(Clock::now() - t).count();
}

static const char* kWindows[] = {"sdl-surface", "sdl-renderer", "glfw", "x11"};
static const char* kTexts[] = {"ft-nocache", "ft-cache", "cairo", "gl-atlas"};
static const char* kPixTexts[] = {"px-bits", "px-cache32", "px-rowlut", "px-gl-atlas"};

static std::vector<std::string> makeLines(int count) {
    static const char* words[] = {"int", "main(void)", "{", "return", "0;", "for", "(size_t", "i", "=", "0;", "i", "<", "n;",
                                  "++i)", "std::vector<float>", "buffer[i]", "+=", "x", "*", "0.5f;", "//", "Hello,", "World!",
                                  "if", "(ptr", "!=", "nullptr)", "free(ptr);", "}", "\"text\"", "#include", "<stdio.h>"};
    std::vector<std::string> lines;
    unsigned s = 12345;
    for (int i = 0; i < count; ++i) {
        std::string l;
        while (l.size() < 100) {
            s = s * 1664525u + 1013904223u;
            l += words[(s >> 16) % (sizeof(words) / sizeof(*words))];
            l += ' ';
        }
        lines.push_back(l);
    }
    return lines;
}

static int runChild(const std::string& wname, const std::string& tname, int frames, const char* font, int px) {
    const int W = 1200, H = 800;
    auto t0 = Clock::now();
    auto win = makeWindow(wname);
    if (!win || !win->init(W, H)) return 2;
    double winInit = msSince(t0);

    auto t1 = Clock::now();
    auto text = makeText(tname);
    if (!text || !text->init(font, px, *win)) return 3;
    if (text->needsGL() && !win->hasGL()) return 4;
    double fontInit = msSince(t1);

    auto lines = makeLines(H / text->lineHeight);
    bool upload = !text->needsGL();

    auto t2 = Clock::now();
    text->render(*win, lines);
    win->present(upload);
    double firstFrame = msSince(t2);

    std::vector<double> render, present;
    for (int i = 0; i < frames; ++i) {
        if (!win->pollEvents()) break;
        auto a = Clock::now();
        text->render(*win, lines);
        double r = msSince(a);
        auto b = Clock::now();
        win->present(upload);
        render.push_back(r);
        present.push_back(msSince(b));
    }
    if (render.empty()) return 5;

    auto mean = [](const std::vector<double>& v) { return std::accumulate(v.begin(), v.end(), 0.0) / v.size(); };
    std::vector<double> sorted = render;
    std::sort(sorted.begin(), sorted.end());
    printf("RESULT %f %f %f %f %f %f %f\n", winInit, fontInit, firstFrame, mean(render), sorted[sorted.size() / 2],
           sorted.back(), mean(present));
    return 0;
}

int main(int argc, char** argv) {
    const char* defFont = "/usr/share/fonts/TTF/DejaVuSansMono.ttf";
    if (argc > 1 && !strcmp(argv[1], "glyph-cache")) return runGlyphCacheBenchmark(argc, argv);
    if (argc >= 7 && !strcmp(argv[1], "child"))
        return runChild(argv[2], argv[3], atoi(argv[4]), argv[5], atoi(argv[6]));

    int frames = argc > 1 ? atoi(argv[1]) : 300;
    int runs = argc > 2 ? atoi(argv[2]) : 3;
    const char* font = argc > 3 ? argv[3] : defFont;
    int px = argc > 4 ? atoi(argv[4]) : 14;
    int scale = argc > 5 ? atoi(argv[5]) : 2;
    FILE* csv = argc > 6 ? fopen(argv[6], "w") : nullptr;
    if (argc > 6 && !csv) {
        perror("open CSV");
        return 1;
    }
    if (csv)
        fprintf(csv, "font_family,window,renderer,trial,window_init_ms,font_init_ms,startup_ms,first_frame_ms,render_mean_ms,present_mean_ms,startup_plus_render_ms\n");

    char exe[4096];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n < 0) return 1;
    exe[n] = 0;

    auto table = [&](const char* family, const char* title, const char* const* texts, size_t count, int arg) {
    printf("\n%s (frames=%d runs=%d, ms; mean +/- sample SD)\n", title, frames, runs);
    printf("%-13s %-11s %19s %19s %19s\n", "window", "text", "startup", "render/frame", "startup+render");
    for (const char* w : kWindows) {
        for (size_t ti = 0; ti < count; ++ti) {
            const char* t = texts[ti];
            std::vector<std::array<double, 7>> samples;
            for (int r = 0; r < runs; ++r) {
                char cmd[8192];
                snprintf(cmd, sizeof(cmd), "'%s' child %s %s %d '%s' %d 2>/dev/null", exe, w, t, frames, font, arg);
                FILE* p = popen(cmd, "r");
                if (!p) continue;
                char line[512];
                double v[7];
                while (fgets(line, sizeof(line), p))
                    if (sscanf(line, "RESULT %lf %lf %lf %lf %lf %lf %lf", v, v + 1, v + 2, v + 3, v + 4, v + 5, v + 6) == 7) {
                        samples.push_back({v[0], v[1], v[2], v[3], v[4], v[5], v[6]});
                        double startup = v[0] + v[1];
                        if (csv)
                            fprintf(csv, "%s,%s,%s,%d,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f\n", family, w, t, r + 1,
                                    v[0], v[1], startup, v[2], v[3], v[6], startup + v[3]);
                    }
                pclose(p);
            }
            if (samples.empty()) {
                printf("%-13s %-11s %s\n", w, t, "n/a");
                continue;
            }
            auto meanSd = [&](auto value) {
                double mean = 0;
                for (const auto& sample : samples) mean += value(sample);
                mean /= samples.size();
                double sumSq = 0;
                for (const auto& sample : samples) {
                    double delta = value(sample) - mean;
                    sumSq += delta * delta;
                }
                double sd = samples.size() > 1 ? std::sqrt(sumSq / (samples.size() - 1)) : 0;
                return std::pair<double, double>{mean, sd};
            };
            auto startup = meanSd([](const auto& s) { return s[0] + s[1]; });
            auto render = meanSd([](const auto& s) { return s[3]; });
            auto combined = meanSd([](const auto& s) { return s[0] + s[1] + s[3]; });
            printf("%-13s %-11s %8.2f +/- %-8.2f %8.3f +/- %-8.3f %8.2f +/- %-8.2f\n", w, t,
                   startup.first, startup.second, render.first, render.second, combined.first, combined.second);
        }
    }
    };

    char title[512];
    snprintf(title, sizeof(title), "TTF font %s, %d px", font, px);
    table("ttf", title, kTexts, sizeof(kTexts) / sizeof(*kTexts), px);
    snprintf(title, sizeof(title), "In-code 8x8 pixel font, scale %d", scale);
    table("pixel", title, kPixTexts, sizeof(kPixTexts) / sizeof(*kPixTexts), scale);
    if (csv) fclose(csv);
    return 0;
}
