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
#include <filesystem>
#include <future>
#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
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
                    bool backendExplicit = true, bool restoreLastFile = false, bool terminalMode = false);
    ~Editor();
    bool initializeWindow();
    void updateWindowTitle();
    int run();
    bool restartRequested() const { return restartPending; }
    int runBenchmark(int frames, const char* screenshotPath);
    void setDebugRedraw(bool enabled) { debugRedraw = enabled; }

private:
    friend struct EditorTestAccess;

    using Clock = std::chrono::steady_clock;

    enum class PanelRedraw { NoPanel, All, Explorer, Terminal, ExtraTerminal };
    bool renderIfDirty();
#ifdef _WIN32
    bool dispatchWin32InputMessage(const MSG& message, bool control, bool shift, bool alt, bool& open);
#endif
    bool initializeNativeWindow();
    bool saveScreenshot(const char* path);
    static double elapsed(Clock::time_point from);
    enum class PointerCursor { Arrow, Text, Hand, ResizeHorizontal, ResizeVertical };
    PointerCursor pointerCursorAt(int x, int y) const;
    void updatePointerCursor(int x, int y);
    int menuBarHeight() const;
    int scaleUi(int value) const;
    int textPaddingPx() const;
    int statusBarHeight() const;
    int scrollbarWidthPx() const;
    int menuItemHeightPx() const;
    int menuWidthPx() const;
    int tabBarHeight() const;
    int tabNavigationWidth() const;
    int tabWidthPx() const;
    size_t visibleTabCount() const;
    int editorContentTop() const;
    int editorContentLeft() const;
    int editorContentRight() const;
    int extraTerminalWidthPx() const;
    int maxExplorerWidthPx() const;
    int maxTerminalHeightPx() const;
        int explorerPanelLeftPx() const;
        int explorerSplitterX() const;
    int textContentLeft() const;
    int textViewportWidth() const;
    int editorContentBottom() const;
    int explorerContentBottom() const;
    int explorerWidthPx() const;
    int terminalHeightPx() const;
    size_t explorerVisibleEntries() const;
    size_t maxExplorerScroll() const;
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
    size_t wrappedSegmentEnd(size_t line, size_t startColumn) const;
    size_t visualRowCount(size_t line) const;
    size_t totalVisualRows() const;
    std::pair<size_t, size_t> visualRowPosition(size_t visualRow) const;
    size_t visualRowForPosition(size_t line, size_t column) const;
    int maxHorizontalScroll() const;
    void ensureCaretHorizontallyVisible();
    void ensureCaretVerticallyVisible();
    int scrollbarThumbHeight(int track) const;
    size_t terminalLineCount() const;
    int terminalOutputTop() const;
    int terminalOutputBottom() const;
    int terminalVisibleRows() const;
    int terminalColumns() const;
    size_t maxTerminalScroll() const;
    int terminalScrollbarThumbHeight(int track) const;
    int extraTerminalVisibleRows() const;
    int extraTerminalColumns() const;
    size_t maxExtraTerminalScroll() const;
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
    void publishClipboardText();
    void pasteClipboard();
    void copyTerminalSelection();
    void updateTerminalSelection(int x, int y);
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
    bool buildGlyphCache(int pixelSize, Glyph* glyphCache, bool uiFont, int* outAscent, int* outLineHeight,
                         unsigned int* atlasTexture = nullptr);
    bool rebuildFontCache(bool uiFont);
    bool ensureTerminalFontCache(int pixelSize);
    const Glyph* terminalGlyphCache(int pixelSize) const;
    int terminalFontAscent(int pixelSize) const;
    int terminalFontLineHeight(int pixelSize) const;
    unsigned int terminalAtlasForSize(int pixelSize) const;
    int activeTerminalFontSize() const;
    int terminalFontSizeFor(int storedSize) const;
    void drawSoftwareGlyph(const Glyph& glyph, int x, int y, float r, float g, float b,
                           int clipLeft = 0, int clipRight = -1);
    void fillSoftwareRect(int x, int y, int w, int h, float r, float g, float b, float alpha = 1.f);
    bool ensureSoftwareImage();
    void presentSoftware(int x = 0, int y = 0, int w = 0, int h = 0);
    void presentSoftwareRegion(int x, int y, int w, int h);
    void redrawSoftwareStatusBar();
    bool redrawSoftwareCaret();
    bool redrawSoftwareLine(size_t row);
    bool redrawSoftwareEditor();
    bool redrawOpenGLLine(size_t row);
    bool redrawOpenGLEditor();
    void draw();
    void drawEditorContents();
    void drawLine(size_t row, bool& blockComment, size_t visualRow = static_cast<size_t>(-1),
                  size_t startColumn = 0, size_t endColumn = static_cast<size_t>(-1), bool firstVisualRow = true);
    void drawCaret();
    void drawCaretLine();
    void setSyntaxColor(int code);
    std::vector<int> syntaxColors(const std::string& line, bool& blockComment) const;
    void drawRect(float x, float y, float w, float h, float r, float g, float b);
    void drawText(const std::string& text, float x, float baseline, float r, float g, float b);
    void drawTerminalText(const std::string& text, float x, float baseline, float r, float g, float b);
    void drawScrollbar();
    void drawStatusBar();
    bool redrawSoftwarePanel(PanelRedraw panel);
    void drawTabCloseControl(size_t index, int tabLeft, int top);
    void redrawSoftwareTabClose(size_t index);
    void updateTabCloseHover(int x, int y);
    void drawMenus();
    void drawDockedPanels(PanelRedraw panel = PanelRedraw::All);
    void drawExtraTerminalPanel();
    void drawTabs();
    void openFolder();
    bool setWorkspaceFolder(const std::string& path);
    void refreshExplorer();
    void activateExplorerEntry(int row);
    void captureActiveTab();
    void restoreTab(size_t index);
    void closeTab(size_t index);
    bool openDocument(const std::string& path);
    void adjustTabScroll();
    void runTerminalCommand();
    bool handleExtraTerminalKey(const EditorKeyEvent& event);
    bool handleTerminalKey(const EditorKeyEvent& event);
    void resizeTerminal();
    void resizeExtraTerminal();
#ifndef _WIN32
    bool startTerminalShell();
    void enterTerminalScreen();
    void scrollTerminalScreen(int lines);
    void writeTerminalCharacter(unsigned char character);
    void writeTerminalCodepoint(char32_t character);
    void drawTerminalGlyph(char32_t character, int x, int baseline, float red, float green, float blue);
    void executeTerminalControl(char command);
    enum class TerminalPointerAction { Press, Release, Move };
    bool handleTerminalPointer(const EditorPointerEvent& event, TerminalPointerAction action);
    bool reportTerminalPointer(const EditorPointerEvent& event, TerminalPointerAction action);
    void resetTerminalMouse();
    void writeTerminalInput(const std::string& input);
    void flushTerminalInput();
    void pollTerminalOutput();
    void stopTerminalShell();
    bool startExtraTerminalShell();
    void writeExtraTerminalInput(const std::string& input);
    void flushExtraTerminalInput();
    void pollExtraTerminalOutput();
    void stopExtraTerminalShell();
#endif

    bool handleKey(const EditorKeyEvent& event);
    enum class Command {
        OpenFile, Save, SaveAs, OpenFolder, Settings, Quit,
        ZoomIn, ZoomOut, ResetZoom, UiZoomIn, UiZoomOut, ResetUiZoom,
        LineNumbers, LineWrap, Explorer, Terminal, ExplorerOnRight, Restart
    };
    struct CommandItem {
        const char* label;
        Command command;
    };
    inline static constexpr CommandItem commands[] = {
        {"Open file", Command::OpenFile}, {"Save", Command::Save},
        {"Save As...", Command::SaveAs}, {"Open Folder...", Command::OpenFolder},
        {"Settings", Command::Settings}, {"Quit", Command::Quit},
        {"Zoom in", Command::ZoomIn}, {"Zoom out", Command::ZoomOut},
        {"Reset zoom", Command::ResetZoom}, {"UI zoom in", Command::UiZoomIn},
        {"UI zoom out", Command::UiZoomOut}, {"Reset UI zoom", Command::ResetUiZoom},
        {"Toggle line numbers", Command::LineNumbers}, {"Toggle line wrap", Command::LineWrap},
        {"Toggle file explorer", Command::Explorer}, {"Toggle terminal", Command::Terminal},
        {"Toggle explorer on right", Command::ExplorerOnRight}, {"Restart", Command::Restart}
    };
    struct CommandPaletteLayout {
        int left, top, width, rowHeight, rows;
    };
    void openCommandPalette();
    std::vector<size_t> matchingCommands() const;
    CommandPaletteLayout commandPaletteLayout() const;
    void executeCommand(Command command);
    void confirmRestart();
    void changeFontSize(int requested);
    void changeUiZoom(int requested);
    void changeUiFontSize(int requested);
    void changeTerminalFontSize(int requested);
    bool loadFile();
    void openFile();
    void saveAs();
    void saveFile();
    void handleModalClick(const EditorPointerEvent& event);
    bool handleModalKey(EditorKey key, const std::string& text);
    void adjustSetting(int row, int delta);
    void drawModal();
    void startFileDialog(bool folder, bool save = false);
    void navigateFileDialog(const std::filesystem::path& path);
    void pollFileDialog();
    void activateFileDialogEntry(size_t index);
    void acceptFileDialog();
    int fileDialogLeft() const;
    int fileDialogTop() const;
    int fileDialogWidth() const;
    int fileDialogHeight() const;
    int fileDialogRows() const;
    void loadPreferences(bool backendExplicit, bool restoreLastFile);
    void savePreferences() const;

    struct DocumentTab {
        std::string filePath;
        std::vector<std::string> lines;
        size_t cursorLine = 0, cursorColumn = 0, scroll = 0;
        size_t selectionAnchorLine = 0, selectionAnchorColumn = 0;
        int horizontalScroll = 0;
        bool selectionActive = false;
    };

    struct ExplorerItem {
        std::filesystem::path path;
        int depth = 0;
        bool directory = false;
    };

    struct FileDialogEntry {
        std::filesystem::path path;
        bool directory = false;
    };
    struct FileDialogResult {
        std::filesystem::path path;
        std::vector<FileDialogEntry> entries;
        std::vector<std::pair<std::string, std::filesystem::path>> places;
        std::vector<ExplorerItem> explorerEntries;
        std::vector<std::string> lines;
        std::string error;
        bool accepted = false;
        bool folder = false;
    };

    struct TerminalSession {
        std::vector<std::string> output;
        std::vector<std::vector<unsigned short>> outputColors;
        std::string input, currentLine;
        std::vector<unsigned short> currentColors;
        int fontSize = kUiFontSize;
        size_t scroll = 0;
        bool selectionActive = false, draggingSelection = false;
        size_t selectionAnchorLine = 0, selectionAnchorColumn = 0;
        size_t selectionEndLine = 0, selectionEndColumn = 0;
        int scrollbarGrabOffset = 0;
#ifndef _WIN32
        std::vector<std::u32string> screen;
        std::unordered_map<char32_t, Glyph> glyphs;
        char32_t utf8Codepoint = 0, utf8Minimum = 0;
        int utf8Remaining = 0;
        std::vector<std::vector<unsigned short>> screenColors;
        std::string pendingInput, escapeSequence;
        int escapeState = 0;
        unsigned short foreground = 256;
        size_t cursorRow = 0, cursorColumn = 0;
        size_t savedCursorRow = 0, savedCursorColumn = 0;
        size_t scrollTop = 0, scrollBottom = 0;
        int screenColumns = 0, screenRows = 0;
        bool screenMode = false, alternateScreen = false, cursorVisible = true;
        bool carriageReturn = false, wrapPending = false, autoWrap = true;
        int mouseMode = 0, mouseButton = 0;
        int mouseColumn = -1, mouseRow = -1;
        bool mouseSgr = false;
        int masterFd = -1, shellPid = -1;
#endif
    };

    struct TerminalFontCache {
        Glyph glyphs[128]{};
        int ascent = 0, lineHeight = 0;
        bool built = false;
#if EDITOR_ENABLE_OPENGL
        GLuint atlas = 0;
#endif
    };

    void withExtraTerminalSession(const std::function<void()>& action);

#ifdef _WIN32
    HWND window = nullptr;
    HDC deviceContext = nullptr;
    HCURSOR activeNativeCursor = nullptr;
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
    Cursor arrowCursor = None, textCursor = None, handCursor = None;
    Cursor resizeHorizontalCursor = None, resizeVerticalCursor = None;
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
    std::unordered_map<int, TerminalFontCache> terminalFontCaches;
    std::vector<std::string> lines;
    std::string filePath;
    std::string clipboardText;
    std::string title = "Lazy Text Editor";
    std::vector<DocumentTab> tabs;
    size_t activeTab = 0, tabScroll = 0;
    std::filesystem::path workspaceRoot;
    std::vector<ExplorerItem> explorerItems;
    std::unordered_set<std::string> expandedExplorerFolders;
    std::vector<std::string> terminalOutput;
    std::vector<std::vector<unsigned short>> terminalOutputColors;
    std::string terminalInput;
    TerminalSession extraTerminalSession;
#ifndef _WIN32
    std::string terminalCurrentLine;
    std::vector<unsigned short> terminalCurrentColors;
    std::vector<std::u32string> terminalScreen;
    std::unordered_map<char32_t, Glyph> terminalGlyphs;
    char32_t terminalUtf8Codepoint = 0;
    char32_t terminalUtf8Minimum = 0;
    int terminalUtf8Remaining = 0;
    std::vector<std::vector<unsigned short>> terminalScreenColors;
    std::string terminalPendingInput;
    std::string terminalEscapeSequence;
    int terminalEscapeState = 0;
    unsigned short terminalForeground = 256;
    size_t terminalCursorRow = 0, terminalCursorColumn = 0;
    size_t terminalSavedCursorRow = 0, terminalSavedCursorColumn = 0;
    size_t terminalScrollTop = 0, terminalScrollBottom = 0;
    int terminalScreenColumns = 0, terminalScreenRows = 0;
    bool terminalScreenMode = false, terminalAlternateScreen = false, terminalCursorVisible = true;
    bool terminalCarriageReturn = false;
    bool terminalWrapPending = false, terminalAutoWrap = true;
    int terminalMouseMode = 0, terminalMouseButton = 0;
    int terminalMouseColumn = -1, terminalMouseRow = -1;
    bool terminalMouseSgr = false;
    int terminalMasterFd = -1, terminalShellPid = -1;
#endif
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
    static constexpr int menuWidth = 220;
    int fontSize = kDefaultFontSize, uiFontSize = kUiFontSize, uiZoomPercent = 100;
    int terminalFontSize = kUiFontSize;
    int caretWidth = 4, scrollbarWidth = 20, textPadding = 0;
    int ascent = 0, lineHeight = 26, uiAscent = 0, uiLineHeight = 16;
    size_t cursorLine = 0, cursorColumn = 0, scroll = 0;
    int horizontalScroll = 0;
    mutable int maxLinePixelWidthCache = 0;
    mutable bool horizontalExtentDirty = true;
    size_t selectionAnchorLine = 0, selectionAnchorColumn = 0;
    int menuOpen = -1, hoveredMenu = -1, hoveredMenuItem = -1;
    int hoveredTabClose = -1;
    int scrollbarGrabOffset = 0, horizontalScrollbarGrabOffset = 0;
    int terminalScrollbarGrabOffset = 0;
    size_t explorerScroll = 0, terminalScroll = 0;
    int explorerWidth = kExplorerWidth, terminalHeight = kTerminalHeight;
    int extraTerminalWidth = 0;
    int explorerScrollbarGrabOffset = 0;
    bool running = true, pointerOverEditorArea = false;
    bool restartPending = false;
    PointerCursor activePointerCursor = PointerCursor::Arrow;
    bool explorerVisible = true, explorerOnRight = false, terminalVisible = true;
    bool terminalFocused = false, extraTerminalFocused = false;
    bool extraTerminalSessionActive = false, drawingExtraTerminalPanel = false;
    bool draggingScrollbar = false, draggingHorizontalScrollbar = false, draggingSelection = false;
    bool draggingExplorerSplitter = false, draggingTerminalSplitter = false, draggingExplorerScrollbar = false;
    bool draggingExtraTerminalSplitter = false;
    bool draggingTerminalScrollbar = false;
    bool draggingExtraTerminalScrollbar = false;
    bool selectionActive = false, awaitingClipboard = false, clipboardFallback = false;
    bool terminalSelectionActive = false, draggingTerminalSelection = false;
    bool draggingExtraTerminalSelection = false;
    bool clipboardPasteToTerminal = false, clipboardPasteToExtraTerminal = false;
    size_t terminalSelectionAnchorLine = 0, terminalSelectionAnchorColumn = 0;
    size_t terminalSelectionEndLine = 0, terminalSelectionEndColumn = 0;
    bool dirty = true, glReady = false, softwareReady = false, x11Only = false, benchmarkTimings = false;
    bool fullscreen = false;
    bool terminalMode = false;
    bool lastDirectPixelPath = false;
#ifndef _WIN32
    bool imageUsesShm = false;
    bool imagePixelLayoutMatches = false;
#endif
    int partialRedrawLine = -1;
    bool partialRedrawCaret = false, partialRedrawEditor = false, debugRedraw = false;
    PanelRedraw partialRedrawPanel = PanelRedraw::NoPanel;
    struct CaretBackground {
        int x = 0, y = 0, width = 0, height = 0;
        size_t line = 0, column = 0, scroll = 0;
        int horizontalScroll = 0;
        std::vector<unsigned int> pixels;
    } caretBackground;
    bool firstPaintLogged = false, caretVisible = true;
    enum class Mode { Normal, Open, Settings, OpenFolder, FileDialog, CommandPalette, RestartConfirm } mode = Mode::Normal;
    std::string commandQuery;
    size_t commandSelected = 0, commandScroll = 0;
    std::string promptText, promptError;
    int settingsRow = 0, tabWidth = 4;
    bool threeColumnLayout = false;
    bool blinkEnabled = true, highlightLine = true, lineNumbers = false, lineWrap = false, preferredSoftware = false;
    static constexpr int kPanelWidth = 400, kPanelHeight = 572, kSettingsRowHeight = 36, kSettingsRows = 14;
    bool internalFileDialog = false;
    bool fileDialogFolder = false, fileDialogSave = false;
    std::filesystem::path fileDialogPath, fileDialogPending;
    std::vector<FileDialogEntry> fileDialogEntries;
    std::vector<std::pair<std::string, std::filesystem::path>> fileDialogPlaces;
    std::vector<std::string> recentLocations;
    std::future<FileDialogResult> fileDialogTask;
    size_t fileDialogSelected = 0, fileDialogScroll = 0;
    std::string fileDialogError, fileDialogName;
    static constexpr int kExplorerWidth = 220, kTerminalHeight = 180, kTabBarHeight = 32;
};
