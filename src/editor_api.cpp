#include "editor.h"

#include <lazy_editor/editor.h>

namespace lazy_editor {

struct Editor::Impl {
    ::Editor editor;

    Impl(const char* path, RendererBackend backend, bool fullscreen, bool backendExplicit, bool restoreLastFile)
        : editor(path, backend == RendererBackend::Software, fullscreen, backendExplicit, restoreLastFile) {}
};

Editor::Editor(const char* path, RendererBackend backend, bool fullscreen, bool backendExplicit, bool restoreLastFile)
    : impl_(std::make_unique<Impl>(path, backend, fullscreen, backendExplicit, restoreLastFile)) {}

Editor::~Editor() = default;

bool Editor::initializeWindow() {
    return impl_->editor.initializeWindow();
}

int Editor::run() {
    return impl_->editor.run();
}

int Editor::runBenchmark(int frames, const char* screenshotPath) {
    return impl_->editor.runBenchmark(frames, screenshotPath);
}

}