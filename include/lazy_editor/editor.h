#pragma once

#include "renderer.h"

#include <memory>

namespace lazy_editor {

class Editor {
public:
    explicit Editor(const char* path = nullptr,
                    RendererBackend backend = RendererBackend::OpenGL,
                    bool fullscreen = false,
                    bool backendExplicit = true,
                    bool restoreLastFile = false,
                    bool terminalMode = false);
    ~Editor();

    Editor(const Editor&) = delete;
    Editor& operator=(const Editor&) = delete;

    bool initializeWindow();
    int run();
    bool restartRequested() const;
    int runBenchmark(int frames, const char* screenshotPath = nullptr);
    void setDebugRedraw(bool enabled);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}