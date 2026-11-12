#include "editor.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <sys/ipc.h>
#include <sys/shm.h>

bool Editor::ensureSoftwareImage() {
    if (image && image->width == width && image->height == height && softwarePixels) return true;
    if (!image || image->width != width || image->height != height) {
        if (image) {
            if (imageUsesShm) {
                XShmDetach(display, &shmInfo);
                XSync(display, False);
                image->data = nullptr;
                XDestroyImage(image);
                image = nullptr;
                if (shmInfo.shmaddr && shmInfo.shmaddr != reinterpret_cast<char*>(-1)) shmdt(shmInfo.shmaddr);
                imageUsesShm = false;
            } else {
                std::free(image->data);
                image->data = nullptr;
                XDestroyImage(image);
                image = nullptr;
            }
        }
        imagePixelLayoutMatches = false;
        shmInfo = {};
        shmInfo.shmid = -1;
        shmInfo.shmaddr = reinterpret_cast<char*>(-1);
        if (XShmQueryExtension(display)) {
            image = XShmCreateImage(display, DefaultVisual(display, DefaultScreen(display)),
                                    unsigned(DefaultDepth(display, DefaultScreen(display))), ZPixmap,
                                    nullptr, &shmInfo, unsigned(width), unsigned(height));
            if (image) {
                size_t imageBytes = size_t(image->bytes_per_line) * height;
                shmInfo.shmid = shmget(IPC_PRIVATE, imageBytes, IPC_CREAT | 0600);
                if (shmInfo.shmid >= 0) {
                    shmInfo.shmaddr = static_cast<char*>(shmat(shmInfo.shmid, nullptr, 0));
                    if (shmInfo.shmaddr != reinterpret_cast<char*>(-1)) {
                        image->data = shmInfo.shmaddr;
                        shmInfo.readOnly = False;
                        if (XShmAttach(display, &shmInfo)) {
                            XSync(display, False);
                            shmctl(shmInfo.shmid, IPC_RMID, nullptr);
                            imageUsesShm = true;
                        }
                    }
                }
                if (!imageUsesShm) {
                    if (shmInfo.shmaddr != reinterpret_cast<char*>(-1)) shmdt(shmInfo.shmaddr);
                    if (shmInfo.shmid >= 0) shmctl(shmInfo.shmid, IPC_RMID, nullptr);
                    image->data = nullptr;
                    XDestroyImage(image);
                    image = nullptr;
                }
            }
        }
        if (!image) {
            image = XCreateImage(display, DefaultVisual(display, DefaultScreen(display)),
                                 unsigned(DefaultDepth(display, DefaultScreen(display))), ZPixmap, 0,
                                 nullptr, unsigned(width), unsigned(height), 32, 0);
            if (!image) return false;
            image->data = static_cast<char*>(std::calloc(size_t(image->bytes_per_line), size_t(height)));
            if (!image->data) {
                XDestroyImage(image);
                image = nullptr;
                return false;
            }
        }
    }
    Visual* targetVisual = DefaultVisual(display, DefaultScreen(display));
    unsigned int endianProbe = 1;
    bool hostLeastSignificantByteFirst = *reinterpret_cast<unsigned char*>(&endianProbe) == 1;
    imagePixelLayoutMatches = sizeof(unsigned int) == 4 && image->bits_per_pixel == 32 &&
                              image->bytes_per_line == width * int(sizeof(unsigned int)) &&
                              image->byte_order == (hostLeastSignificantByteFirst ? LSBFirst : MSBFirst) &&
                              targetVisual->red_mask == 0x00ff0000ul &&
                              targetVisual->green_mask == 0x0000ff00ul &&
                              targetVisual->blue_mask == 0x000000fful;
    if (imageUsesShm && imagePixelLayoutMatches) {
        softwarePixelStorage.clear();
        softwarePixels = reinterpret_cast<unsigned int*>(image->data);
    } else {
        softwarePixelStorage.assign(size_t(width) * height, 0u);
        softwarePixels = softwarePixelStorage.data();
    }
    if (!image) {
        softwarePixelStorage.assign(size_t(width) * height, 0u);
        softwarePixels = softwarePixelStorage.data();
        return false;
    }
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
    if (w == 0 || h == 0) return;
    const auto conversionStart = benchmarkTimings ? Clock::now() : Clock::time_point{};
    Visual* targetVisual = DefaultVisual(display, DefaultScreen(display));
    lastDirectPixelPath = imagePixelLayoutMatches;
    char* allocatedImageData = image->data;
    if (lastDirectPixelPath) {
        if (!imageUsesShm) {
            image->data = reinterpret_cast<char*>(softwarePixels);
        }
    } else {
        auto makeChannelTable = [](unsigned long mask) {
            std::array<unsigned long, 256> table{};
            if (!mask) return table;
            unsigned int shift = 0;
            while (((mask >> shift) & 1ul) == 0) ++shift;
            unsigned long maxValue = mask >> shift;
            for (size_t value = 0; value < table.size(); ++value)
                table[value] = (static_cast<unsigned long>(value) * maxValue / 255ul << shift) & mask;
            return table;
        };
        const auto redTable = makeChannelTable(targetVisual->red_mask);
        const auto greenTable = makeChannelTable(targetVisual->green_mask);
        const auto blueTable = makeChannelTable(targetVisual->blue_mask);
        if (image->bits_per_pixel % 8 == 0 && image->bits_per_pixel <= int(sizeof(unsigned long) * 8)) {
            int bytesPerPixel = image->bits_per_pixel / 8;
            bool leastSignificantByteFirst = image->byte_order == LSBFirst;
            for (int rowIndex = y; rowIndex < y + h; ++rowIndex) {
                unsigned char* row = reinterpret_cast<unsigned char*>(image->data) + size_t(rowIndex) * image->bytes_per_line;
                const unsigned int* source = softwarePixels + size_t(rowIndex) * width;
                for (int column = x; column < x + w; ++column) {
                    unsigned int rgb = source[column];
                    unsigned long pixel = redTable[(rgb >> 16) & 0xffu] |
                                          greenTable[(rgb >> 8) & 0xffu] |
                                          blueTable[rgb & 0xffu];
                    unsigned char* destination = row + size_t(column) * bytesPerPixel;
                    for (int byte = 0; byte < bytesPerPixel; ++byte) {
                        int shift = (leastSignificantByteFirst ? byte : bytesPerPixel - 1 - byte) * 8;
                        destination[byte] = static_cast<unsigned char>(pixel >> shift);
                    }
                }
            }
        } else {
            for (int row = y; row < y + h; ++row) {
                const unsigned int* source = softwarePixels + size_t(row) * width;
                for (int column = x; column < x + w; ++column) {
                    unsigned int rgb = source[column];
                    unsigned long pixel = redTable[(rgb >> 16) & 0xffu] |
                                          greenTable[(rgb >> 8) & 0xffu] |
                                          blueTable[rgb & 0xffu];
                    XPutPixel(image, column, row, pixel);
                }
            }
        }
    }
    if (benchmarkTimings) lastPixelConversionMs = elapsed(conversionStart);
    const auto uploadStart = benchmarkTimings ? Clock::now() : Clock::time_point{};
    if (imageUsesShm) {
        if (XShmPutImage(display, window, gc, image, x, y, x, y, unsigned(w), unsigned(h), True)) {
            XEvent event{};
            XIfEvent(display, &event, [](Display*, XEvent* candidate, XPointer expectedSegment) -> Bool {
                auto* completion = reinterpret_cast<XShmCompletionEvent*>(candidate);
                auto* segment = reinterpret_cast<ShmSeg*>(expectedSegment);
                return candidate->type == XShmGetEventBase(candidate->xany.display) + ShmCompletion &&
                       completion->shmseg == *segment;
            }, reinterpret_cast<XPointer>(&shmInfo.shmseg));
        } else {
            XPutImage(display, window, gc, image, x, y, x, y, unsigned(w), unsigned(h));
            XFlush(display);
        }
    } else {
        XPutImage(display, window, gc, image, x, y, x, y, unsigned(w), unsigned(h));
        if (lastDirectPixelPath) image->data = allocatedImageData;
        XFlush(display);
    }
    if (benchmarkTimings) lastX11UploadMs = elapsed(uploadStart);
}

