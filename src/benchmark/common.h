#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// Window backends expose a 32-bit ARGB CPU framebuffer (fb) and present it.
struct AppWindow {
    virtual ~AppWindow() = default;
    virtual bool init(int w, int h) = 0;
    // upload=false: content was already drawn through GL, only swap.
    virtual void present(bool upload) = 0;
    virtual bool pollEvents() = 0;  // false when the window was closed
    virtual bool hasGL() const { return false; }

    int w = 0, h = 0;
    std::vector<uint32_t> fb;
};

struct TextRenderer {
    virtual ~TextRenderer() = default;
    virtual bool init(const char* fontPath, int px, AppWindow& win) = 0;
    virtual void render(AppWindow& win, const std::vector<std::string>& lines) = 0;
    virtual bool needsGL() const { return false; }

    int lineHeight = 0;
};

std::unique_ptr<AppWindow> makeWindow(const std::string& name);
std::unique_ptr<TextRenderer> makeText(const std::string& name);
