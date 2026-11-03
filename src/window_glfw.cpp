#define GL_GLEXT_PROTOTYPES
#include <GLFW/glfw3.h>

#include "common.h"

namespace {

struct GlfwWindow : AppWindow {
    ~GlfwWindow() override {
        if (win) glfwDestroyWindow(win);
        glfwTerminate();
    }

    bool init(int W, int H) override {
        if (!glfwInit()) return false;
        w = W;
        h = H;
        fb.assign(size_t(W) * H, 0xFFFFFFFFu);
        win = glfwCreateWindow(W, H, "bench", nullptr, nullptr);
        if (!win) return false;
        glfwMakeContextCurrent(win);
        glfwSwapInterval(0);
        present(true);
        return true;
    }

    void present(bool upload) override {
        if (upload) {
            glViewport(0, 0, w, h);
            glDisable(GL_TEXTURE_2D);
            glDisable(GL_BLEND);
            glMatrixMode(GL_PROJECTION);
            glLoadIdentity();
            glMatrixMode(GL_MODELVIEW);
            glLoadIdentity();
            glRasterPos2i(-1, 1);
            glPixelZoom(1.f, -1.f);
            glDrawPixels(w, h, GL_BGRA, GL_UNSIGNED_BYTE, fb.data());
        }
        glfwSwapBuffers(win);
        glFinish();
    }

    bool pollEvents() override {
        glfwPollEvents();
        return !glfwWindowShouldClose(win);
    }

    bool hasGL() const override { return true; }

    GLFWwindow* win = nullptr;
};

}  // namespace

std::unique_ptr<AppWindow> makeGlfwWindow() { return std::make_unique<GlfwWindow>(); }
