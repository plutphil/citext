#include "editor.h"

#include <lazy_editor/editor.h>

namespace lazy_editor {

struct Editor::Impl {
    ::Editor editor;

    Impl(const char* path, RendererBackend backend, bool fullscreen, bool backendExplicit, bool restoreLastFile,
         bool terminalMode)
        : editor(path, backend == RendererBackend::Software, fullscreen, backendExplicit, restoreLastFile, terminalMode) {}
};

Editor::Editor(const char* path, RendererBackend backend, bool fullscreen, bool backendExplicit, bool restoreLastFile,
               bool terminalMode)
    : impl_(std::make_unique<Impl>(path, backend, fullscreen, backendExplicit, restoreLastFile, terminalMode)) {}

Editor::~Editor() = default;

bool Editor::initializeWindow() {
    return impl_->editor.initializeWindow();
}

int Editor::run() {
    return impl_->editor.run();
}

bool Editor::restartRequested() const {
    return impl_->editor.restartRequested();
}

int Editor::runBenchmark(int frames, const char* screenshotPath) {
    return impl_->editor.runBenchmark(frames, screenshotPath);
}

void Editor::setDebugRedraw(bool enabled) {
    impl_->editor.setDebugRedraw(enabled);
}

}