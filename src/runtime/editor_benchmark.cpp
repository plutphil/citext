#include "editor.h"

#include <algorithm>
#include <cstdio>
#include <numeric>

int Editor::runBenchmark(int frames, const char* screenshotPath) {
    if (frames < 1) frames = 1;
    if (!initializeWindow()) return 1;
    benchmarkTimings = x11Only;

#ifdef _WIN32
    captureGlFrame = screenshotPath && !x11Only;
#endif
    auto firstFrameStart = Clock::now();
    if (!renderIfDirty()) return 1;
    double firstFrameDuration = elapsed(firstFrameStart);
    double startupDuration = elapsed(start);
    if (screenshotPath && !saveScreenshot(screenshotPath)) return 1;

    std::vector<double> frameTimes;
    std::vector<double> softwareDrawTimes, softwarePresentTimes, pixelConversionTimes, x11UploadTimes;
    frameTimes.reserve(size_t(frames));
    if (x11Only) {
        softwareDrawTimes.reserve(size_t(frames));
        softwarePresentTimes.reserve(size_t(frames));
        pixelConversionTimes.reserve(size_t(frames));
        x11UploadTimes.reserve(size_t(frames));
    }
    for (int frame = 0; frame < frames; ++frame) {
        dirty = true;
        auto frameStart = Clock::now();
        if (!renderIfDirty()) return 1;
        frameTimes.push_back(elapsed(frameStart));
        if (x11Only) {
            softwareDrawTimes.push_back(lastSoftwareDrawMs);
            softwarePresentTimes.push_back(lastSoftwarePresentMs);
            pixelConversionTimes.push_back(lastPixelConversionMs);
            x11UploadTimes.push_back(lastX11UploadMs);
        }
    }
    std::sort(frameTimes.begin(), frameTimes.end());
    double mean = std::accumulate(frameTimes.begin(), frameTimes.end(), 0.0) / frameTimes.size();
    double median = frameTimes[(frameTimes.size() - 1) / 2];
    size_t p95Index = (frameTimes.size() * 95 + 99) / 100 - 1;
#ifdef _WIN32
    constexpr const char* softwareBackendName = "software";
#else
    constexpr const char* softwareBackendName = "x11";
#endif
        printf("EDITOR_BENCH backend=%s size=%dx%d window_init_ms=%.3f renderer_init_ms=%.3f startup_ms=%.3f "
            "first_frame_ms=%.3f steady_mean_ms=%.3f steady_median_ms=%.3f steady_p95_ms=%.3f frames=%zu screenshot=%s\n",
            x11Only ? softwareBackendName : "gl", width, height, windowInitDuration, rendererInitDuration, startupDuration,
           firstFrameDuration, mean, median, frameTimes[p95Index], frameTimes.size(),
           screenshotPath ? screenshotPath : "none");
    if (x11Only) {
        double softwareDrawMean = std::accumulate(softwareDrawTimes.begin(), softwareDrawTimes.end(), 0.0) / softwareDrawTimes.size();
        double softwarePresentMean = std::accumulate(softwarePresentTimes.begin(), softwarePresentTimes.end(), 0.0) / softwarePresentTimes.size();
        double x11UploadMean = std::accumulate(x11UploadTimes.begin(), x11UploadTimes.end(), 0.0) / x11UploadTimes.size();
    #ifdef _WIN32
        printf("SOFTWARE_STAGES software_draw_mean_ms=%.3f software_present_mean_ms=%.3f measured_total_mean_ms=%.3f frames=%zu\n",
               softwareDrawMean, softwarePresentMean, mean, frameTimes.size());
        printf("GDI_PRESENT upload_mean_ms=%.3f direct_framebuffer=%s frames=%zu\n",
               x11UploadMean, lastDirectPixelPath ? "yes" : "no", frameTimes.size());
    #else
        double pixelConversionMean = std::accumulate(pixelConversionTimes.begin(), pixelConversionTimes.end(), 0.0) / pixelConversionTimes.size();
        printf("X11_STAGES software_draw_mean_ms=%.3f software_present_mean_ms=%.3f measured_total_mean_ms=%.3f frames=%zu\n",
               softwareDrawMean, softwarePresentMean, mean, frameTimes.size());
         printf("X11_PRESENT pixel_conversion_mean_ms=%.3f x11_upload_mean_ms=%.3f direct_framebuffer=%s frames=%zu\n",
             pixelConversionMean, x11UploadMean, lastDirectPixelPath ? "yes" : "no", frameTimes.size());
    #endif
        std::vector<double> caretLineTimes;
        caretLineTimes.reserve(size_t(frames));
        for (int frame = 0; frame < frames; ++frame) {
            caretVisible = !caretVisible;
            auto partialStart = Clock::now();
            if (!redrawSoftwareLine(cursorLine)) break;
            caretLineTimes.push_back(elapsed(partialStart));
        }
        if (!caretLineTimes.empty()) {
            double caretLineMean = std::accumulate(caretLineTimes.begin(), caretLineTimes.end(), 0.0) / caretLineTimes.size();
        #ifdef _WIN32
                 printf("SOFTWARE_PARTIAL caret_line_mean_ms=%.3f region=%dx%d frames=%zu\n",
                     caretLineMean, std::max(1, width - scrollbarWidthPx()), lineHeight, caretLineTimes.size());
        #else
                 printf("X11_PARTIAL caret_line_mean_ms=%.3f region=%dx%d frames=%zu\n",
                   caretLineMean, std::max(1, width - scrollbarWidthPx()), lineHeight, caretLineTimes.size());
        #endif
        }
    }
    return 0;
}

