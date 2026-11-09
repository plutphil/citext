#include <SDL.h>

#include "common.h"

namespace {

struct SdlWindow : AppWindow {
    explicit SdlWindow(bool accel) : accel(accel) {}
    ~SdlWindow() override {
        if (tex) SDL_DestroyTexture(tex);
        if (wrap) SDL_FreeSurface(wrap);
        if (ren) SDL_DestroyRenderer(ren);
        if (win) SDL_DestroyWindow(win);
        SDL_Quit();
    }

    bool init(int W, int H) override {
        if (SDL_Init(SDL_INIT_VIDEO) != 0) return false;
        w = W;
        h = H;
        fb.assign(size_t(W) * H, 0xFFFFFFFFu);
        win = SDL_CreateWindow("bench", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, W, H, SDL_WINDOW_SHOWN);
        if (!win) return false;
        if (accel) {
            ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED);
            if (!ren) return false;
            tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, W, H);
            if (!tex) return false;
        } else {
            wrap = SDL_CreateRGBSurfaceWithFormatFrom(fb.data(), W, H, 32, W * 4, SDL_PIXELFORMAT_ARGB8888);
            if (!wrap) return false;
        }
        present(true);
        return true;
    }

    void present(bool) override {
        if (accel) {
            SDL_UpdateTexture(tex, nullptr, fb.data(), w * 4);
            SDL_RenderCopy(ren, tex, nullptr, nullptr);
            SDL_RenderPresent(ren);
        } else {
            SDL_Surface* s = SDL_GetWindowSurface(win);
            SDL_BlitSurface(wrap, nullptr, s, nullptr);
            SDL_UpdateWindowSurface(win);
        }
    }

    bool pollEvents() override {
        SDL_Event e;
        bool open = true;
        while (SDL_PollEvent(&e))
            if (e.type == SDL_QUIT) open = false;
        return open;
    }

    bool accel;
    SDL_Window* win = nullptr;
    SDL_Renderer* ren = nullptr;
    SDL_Texture* tex = nullptr;
    SDL_Surface* wrap = nullptr;
};

}  // namespace

std::unique_ptr<AppWindow> makeSdlWindow(bool accel) { return std::make_unique<SdlWindow>(accel); }
