#pragma once

#include <lazy_editor/input.h>
#include <lazy_editor/platform.h>
#include <lazy_editor/renderer.h>

#ifndef EDITOR_ENABLE_OPENGL
#define EDITOR_ENABLE_OPENGL 1
#endif

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#if EDITOR_ENABLE_OPENGL
#include <GL/gl.h>
#endif
#else
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XShm.h>
#if EDITOR_ENABLE_OPENGL
#include <GL/gl.h>
#include <GL/glx.h>
#endif
#endif

#include <chrono>
#include <string>
#include <vector>

#ifdef _WIN32
bool editorKeyEventFromNativeMessage(UINT message, WPARAM wParam, bool control, bool shift, bool alt,
                                     EditorKeyEvent& event);
bool editorTextEventFromNativeMessage(UINT message, WPARAM wParam, bool control, bool shift, bool alt,
                                      EditorKeyEvent& event);
#endif

class Editor {
public:
    explicit Editor(const char* path, bool x11Only = false, bool fullscreen = false,
                    bool backendExplicit = true, bool restoreLastFile = false);
    ~Editor();
    bool initializeWindow();
    void updateWindowTitle();
    int run();
    int runBenchmark(int frames, const char* screenshotPath);

private:
    friend struct EditorTestAccess;

    using Clock = std::chrono::steady_clock;

    bool renderIfDirty();
#ifdef _WIN32
    bool dispatchWin32InputMessage(const MSG& message, bool control, bool shift, bool alt, bool& open);
#endif
    bool initializeNativeWindow();
    bool saveScreenshot(const char* path);
    static double elapsed(Clock::time_point from);
    int menuBarHeight() const;
    int scaleUi(int value) const;
    int textPaddingPx() const;
    int statusBarHeight() const;
    int scrollbarWidthPx() const;
    int menuItemHeightPx() const;
    int menuWidthPx() const;
    int visibleRows() const;
    size_t maxScroll() const;
    int horizontalScrollbarHeight() const;
    int horizontalScrollbarTop() const;
    int horizontalScrollbarTrackLeft() const;
    int horizontalScrollbarTrackWidth() const;
    int horizontalScrollbarThumbWidth() const;
    int horizontalScrollbarThumbLeft() const;
    int lineNumberGutterWidth() const;
    int textPixelWidth(size_t line, size_t column) const;
    int maxHorizontalScroll() const;
    void ensureCaretHorizontallyVisible();
    int scrollbarThumbHeight(int track) const;
    void handleButtonPress(const EditorPointerEvent& event);
    void handlePointerMove(int x, int y);
    void cancelPointerDrag();
    void placeCaret(int x, int y);
    bool hasSelection() const;
    void clearSelection();
    void updateSelection();
    void deleteSelection();
    void insertText(const std::string& text);
    void copySelection();
    void pasteClipboard();
#ifndef _WIN32
    void handleSelectionEvent(XEvent& event);
#endif

    bool initializeGL();
    bool initializeSoftware();
    bool beginRendererFrame();
    void endRendererFrame();
    RendererBackend rendererBackend() const;
#if EDITOR_ENABLE_OPENGL
    bool beginGLFrame();
    void endGLFrame();
    void drawGLRect(float x, float y, float w, float h, float r, float g, float b);
    void drawGLText(const std::string& text, float x, float baseline, float r, float g, float b);
#endif
    bool beginSoftwareFrame();
    void endSoftwareFrame();
    bool buildGlyphCache(int pixelSize, Glyph* glyphCache, bool uiFont, int* outAscent, int* outLineHeight);
    void drawSoftwareGlyph(const Glyph& glyph, int x, int y, float r, float g, float b);
    void fillSoftwareRect(int x, int y, int w, int h, float r, float g, float b, float alpha = 1.f);
    bool ensureSoftwareImage();
    void presentSoftware(int x = 0, int y = 0, int w = 0, int h = 0);
    bool redrawSoftwareLine(size_t row);
    void draw();
    void drawLine(size_t row, bool& blockComment);
    void drawCaret();
    void drawCaretLine();
    void setSyntaxColor(int code);
    std::vector<int> syntaxColors(const std::string& line, bool& blockComment) const;
    void drawRect(float x, float y, float w, float h, float r, float g, float b);
    void drawText(const std::string& text, float x, float baseline, float r, float g, float b);
    void drawScrollbar();
    void drawStatusBar();
    void drawMenus();

    bool handleKey(const EditorKeyEvent& event);
    void changeFontSize(int requested);
    void changeUiZoom(int requested);
    void changeUiFontSize(int requested);
    bool loadFile();
    void openFile();
    void saveFile();
    void handleModalClick(const EditorPointerEvent& event);
    bool handleModalKey(EditorKey key, const std::string& text);
    void adjustSetting(int row, int delta);
    void drawModal();
    void loadPreferences(bool backendExplicit, bool restoreLastFile);
    void savePreferences() const;

#ifdef _WIN32
    HWND window = nullptr;
    HDC deviceContext = nullptr;
    bool captureGlFrame = false;
    std::vector<unsigned char> glScreenshotPixels;
#if EDITOR_ENABLE_OPENGL
    HGLRC context = nullptr;
#endif
#else
    Display* display = nullptr;
    XVisualInfo* visual = nullptr;
    Colormap colormap = 0;
    Window window = 0;
#if EDITOR_ENABLE_OPENGL
    GLXContext context = nullptr;
#endif
    Atom wmDelete = 0;
    Atom clipboardAtom = 0, utf8Atom = 0, targetsAtom = 0, clipboardProperty = 0;
#endif
#if EDITOR_ENABLE_OPENGL
    GLuint atlas = 0;
    GLuint uiAtlas = 0;
#endif
#ifdef _WIN32
    std::vector<uint32_t> softwarePixelStorage;
    uint32_t* softwarePixels = nullptr;
#else
    GC gc = nullptr;
    XImage* image = nullptr;
    XShmSegmentInfo shmInfo{};
    std::vector<unsigned int> softwarePixelStorage;
    unsigned int* softwarePixels = nullptr;
#endif
    Glyph glyphs[128]{};
    Glyph uiGlyphs[128]{};
    std::vector<std::string> lines;
    std::string filePath;
    std::string clipboardText;
    std::string title = "Lazy Text Editor";
    Clock::time_point start{}, windowShownAt{}, nextBlink{};
    double windowInitDuration = 0, rendererInitDuration = 0;
    double lastFrameMs = 0;
    double lastSoftwareDrawMs = 0, lastSoftwarePresentMs = 0;
    double lastPixelConversionMs = 0, lastX11UploadMs = 0;
    int width = 1000, height = 700;
    static constexpr int kDefaultFontSize = 22;
    static constexpr int kUiFontSize = 14;
    static constexpr int kMenuBarHeight = 30;
    static constexpr int kStatusBarHeight = 20;
    static constexpr int menuItemHeight = 32;
    static constexpr int menuWidth = 180;
    int fontSize = kDefaultFontSize, uiFontSize = kUiFontSize, uiZoomPercent = 100;
    int caretWidth = 4, scrollbarWidth = 20, textPadding = 0;
    int ascent = 0, lineHeight = 26, uiAscent = 0, uiLineHeight = 16;
    size_t cursorLine = 0, cursorColumn = 0, scroll = 0;
    int horizontalScroll = 0;
    mutable int maxLinePixelWidthCache = 0;
    mutable bool horizontalExtentDirty = true;
    size_t selectionAnchorLine = 0, selectionAnchorColumn = 0;
    int menuOpen = -1, hoveredMenu = -1, hoveredMenuItem = -1;
    int scrollbarGrabOffset = 0, horizontalScrollbarGrabOffset = 0;
    bool running = true, pointerOverEditorArea = false;
    bool draggingScrollbar = false, draggingHorizontalScrollbar = false, draggingSelection = false;
    bool selectionActive = false, awaitingClipboard = false, clipboardFallback = false;
    bool dirty = true, glReady = false, softwareReady = false, x11Only = false, benchmarkTimings = false;
    bool fullscreen = false;
    bool lastDirectPixelPath = false;
#ifndef _WIN32
    bool imageUsesShm = false;
    bool imagePixelLayoutMatches = false;
#endif
    int partialRedrawLine = -1;
    bool firstPaintLogged = false, caretVisible = true;
    enum class Mode { Normal, Open, Settings } mode = Mode::Normal;
    std::string promptText, promptError;
    int settingsRow = 0, tabWidth = 4;
    bool blinkEnabled = true, highlightLine = true, lineNumbers = false, preferredSoftware = false;
    static constexpr int kPanelWidth = 400, kPanelHeight = 500, kSettingsRowHeight = 36, kSettingsRows = 12;
};
