#include <X11/Xlib.h>
#include <X11/Xutil.h>

#include "common.h"

namespace {

struct X11Window : AppWindow {
    ~X11Window() override {
        if (img) {
            img->data = nullptr;  // owned by fb
            XDestroyImage(img);
        }
        if (gc) XFreeGC(d, gc);
        if (d) {
            if (xw) XDestroyWindow(d, xw);
            XCloseDisplay(d);
        }
    }

    bool init(int W, int H) override {
        d = XOpenDisplay(nullptr);
        if (!d) return false;
        w = W;
        h = H;
        fb.assign(size_t(W) * H, 0xFFFFFFFFu);
        int scr = DefaultScreen(d);
        xw = XCreateSimpleWindow(d, RootWindow(d, scr), 0, 0, W, H, 0, 0, WhitePixel(d, scr));
        XStoreName(d, xw, "bench");
        wmDelete = XInternAtom(d, "WM_DELETE_WINDOW", False);
        XSetWMProtocols(d, xw, &wmDelete, 1);
        XSelectInput(d, xw, ExposureMask | StructureNotifyMask);
        XMapWindow(d, xw);
        for (XEvent e;;) {
            XNextEvent(d, &e);
            if (e.type == Expose) break;
        }
        gc = XCreateGC(d, xw, 0, nullptr);
        img = XCreateImage(d, DefaultVisual(d, scr), DefaultDepth(d, scr), ZPixmap, 0,
                           reinterpret_cast<char*>(fb.data()), W, H, 32, 0);
        if (!img) return false;
        present(true);
        return true;
    }

    void present(bool) override {
        XPutImage(d, xw, gc, img, 0, 0, 0, 0, w, h);
        XSync(d, False);
    }

    bool pollEvents() override {
        bool open = true;
        while (XPending(d)) {
            XEvent e;
            XNextEvent(d, &e);
            if (e.type == ClientMessage && Atom(e.xclient.data.l[0]) == wmDelete) open = false;
        }
        return open;
    }

    Display* d = nullptr;
    ::Window xw = 0;
    GC gc = nullptr;
    XImage* img = nullptr;
    Atom wmDelete = 0;
};

}  // namespace

std::unique_ptr<AppWindow> makeX11Window() { return std::make_unique<X11Window>(); }
