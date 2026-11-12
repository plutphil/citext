#include "editor.h"

#include <algorithm>

bool Editor::ensureSoftwareImage() {
    if (softwarePixels && softwarePixelStorage.size() == size_t(width) * height) return true;
    if (width <= 0 || height <= 0) return false;
    softwarePixelStorage.assign(size_t(width) * height, 0u);
    softwarePixels = softwarePixelStorage.data();
    return true;
}

void Editor::presentSoftwareRegion(int x, int y, int w, int h) {
    if (!ensureSoftwareImage()) return;
    if (w <= 0 || h <= 0) {
        x = 0;
        y = 0;
        w = width;
        h = height;
    }
    x = std::clamp(x, 0, width);
    y = std::clamp(y, 0, height);
    w = std::clamp(w, 0, width - x);
    h = std::clamp(h, 0, height - y);
    if (w <= 0 || h <= 0) return;
    BITMAPINFO bitmap{};
    bitmap.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bitmap.bmiHeader.biWidth = width;
    bitmap.bmiHeader.biHeight = -height;
    bitmap.bmiHeader.biPlanes = 1;
    bitmap.bmiHeader.biBitCount = 32;
    bitmap.bmiHeader.biCompression = BI_RGB;
    if (benchmarkTimings) lastX11UploadMs = 0;
    StretchDIBits(deviceContext, x, y, w, h, x, y, w, h, softwarePixels,
                  &bitmap, DIB_RGB_COLORS, SRCCOPY);
    GdiFlush();
}

