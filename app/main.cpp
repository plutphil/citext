#include <lazy_editor/editor.h>

#include <cstdio>
#include <cstdlib>
#include <string>

int main(int argc, char** argv) {
    bool x11Only = false;
    bool fullscreen = false;
    bool terminalMode = false;
    bool benchmark = false;
    bool benchmarkGL = false;
    bool rendererExplicit = false;
    const char* path = nullptr;
    const char* screenshotPath = nullptr;
    int frames = 60;
    for (int i = 1; i < argc; ++i) {
        std::string argument = argv[i];
        if (argument == "--x11-only") {
            x11Only = true;
            rendererExplicit = true;
        }
        else if (argument == "--fullscreen") fullscreen = true;
        else if (argument == "--terminal") terminalMode = true;
        else if (argument == "--benchmark") {
            if (++i >= argc) {
                std::fprintf(stderr, "--benchmark requires x11 or gl\n");
                return 2;
            }
            std::string backend = argv[i];
            if (backend != "x11" && backend != "gl") {
                std::fprintf(stderr, "--benchmark backend must be x11 or gl\n");
                return 2;
            }
            benchmark = true;
            benchmarkGL = backend == "gl";
            x11Only = !benchmarkGL;
            rendererExplicit = true;
        } else if (argument == "--frames") {
            if (++i >= argc) {
                std::fprintf(stderr, "--frames requires a positive count\n");
                return 2;
            }
            frames = std::atoi(argv[i]);
            if (frames < 1) {
                std::fprintf(stderr, "--frames requires a positive count\n");
                return 2;
            }
        } else if (argument == "--screenshot") {
            if (++i >= argc) {
                std::fprintf(stderr, "--screenshot requires a path\n");
                return 2;
            }
            screenshotPath = argv[i];
        } else if (argument == "--help") {
            std::printf("Usage: citetext [--x11-only] [--fullscreen] [--terminal] [file]\n"
                        "       citetext --benchmark x11|gl [--fullscreen] [--frames N] [--screenshot file.ppm] [file]\n");
            return 0;
        } else if (!path) path = argv[i];
        else {
            std::fprintf(stderr, "Unexpected argument: %s\n", argv[i]);
            return 2;
        }
    }
#if !EDITOR_ENABLE_OPENGL
    x11Only = true;
    if (benchmark && benchmarkGL) {
        std::fprintf(stderr, "This build has no OpenGL benchmark mode\n");
        return 2;
    }
#endif
    lazy_editor::Editor editor(path,
                               x11Only ? RendererBackend::Software : RendererBackend::OpenGL,
                               fullscreen, rendererExplicit, path == nullptr && !benchmark && !terminalMode,
                               terminalMode);
    if (benchmark) return editor.runBenchmark(frames, screenshotPath);
    if (!editor.initializeWindow()) return 1;
    return editor.run();
}
