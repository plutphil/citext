#include "editor.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

using namespace std::chrono;

namespace {

std::filesystem::path preferencesFilePath() {
#ifdef _WIN32
    const char* base = std::getenv("APPDATA");
    if (!base || !*base) return {};
    return std::filesystem::path(base) / "citetext" / "settings.ini";
#else
    const char* configHome = std::getenv("XDG_CONFIG_HOME");
    if (configHome && *configHome) return std::filesystem::path(configHome) / "citetext" / "settings.ini";
    const char* home = std::getenv("HOME");
    if (!home || !*home) return {};
    return std::filesystem::path(home) / ".config" / "citetext" / "settings.ini";
#endif
}

}  // namespace

Editor::Editor(const char* path, bool softwareOnly, bool useFullscreen, bool backendExplicit, bool restoreLastFile,
               bool terminalMode)
    : filePath(path ? path : ""), x11Only(softwareOnly), fullscreen(useFullscreen), terminalMode(terminalMode) {
    start = Clock::now();
    loadPreferences(backendExplicit, restoreLastFile);
    if (terminalMode) {
        explorerVisible = false;
        threeColumnLayout = false;
        terminalVisible = true;
        terminalFocused = true;
    }
#if !EDITOR_ENABLE_OPENGL
    x11Only = true;
#endif
    if (!filePath.empty() && loadFile()) {
        title = "Lazy Text Editor - " + filePath;
        if (path) savePreferences();
    } else if (!path) {
        filePath.clear();
    }
    if (lines.empty()) lines.emplace_back();
    std::error_code explorerError;
    if (workspaceRoot.empty() || !std::filesystem::is_directory(workspaceRoot, explorerError))
        workspaceRoot = std::filesystem::current_path(explorerError);
    refreshExplorer();
    DocumentTab initialTab;
    initialTab.filePath = filePath;
    initialTab.lines = lines;
    tabs.push_back(std::move(initialTab));
}

void Editor::loadPreferences(bool backendExplicit, bool restoreLastFile) {
    std::ifstream input(preferencesFilePath());
    std::string lastFile;
    std::string savedWorkspace;
    std::string line;
    bool rendererConfigured = false;
    while (std::getline(input, line)) {
        const size_t separator = line.find('=');
        if (separator == std::string::npos) continue;
        const std::string key = line.substr(0, separator);
        const std::string value = line.substr(separator + 1);
        try {
            if (key == "font_size") fontSize = std::clamp(std::stoi(value), 8, 96);
            else if (key == "tab_width") tabWidth = std::clamp(std::stoi(value), 1, 8);
            else if (key == "blink_enabled") blinkEnabled = std::stoi(value) != 0;
            else if (key == "highlight_line") highlightLine = std::stoi(value) != 0;
            else if (key == "ui_zoom") uiZoomPercent = std::clamp(std::stoi(value), 50, 200);
            else if (key == "ui_font_size") uiFontSize = std::clamp(std::stoi(value), 8, 48);
            else if (key == "terminal_font_size") terminalFontSize = std::clamp(std::stoi(value), 8, 48);
            else if (key == "extra_terminal_font_size") extraTerminalSession.fontSize = std::clamp(std::stoi(value), 8, 48);
            else if (key == "caret_width") caretWidth = std::clamp(std::stoi(value), 1, 12);
            else if (key == "scrollbar_width") scrollbarWidth = std::clamp(std::stoi(value), 16, 32);
            else if (key == "text_padding") textPadding = std::clamp(std::stoi(value), 0, 16);
            else if (key == "line_numbers") lineNumbers = std::stoi(value) != 0;
            else if (key == "internal_file_dialog") internalFileDialog = std::stoi(value) != 0;
            else if (key == "explorer_on_right") explorerOnRight = std::stoi(value) != 0;
            else if (key == "three_column_layout") threeColumnLayout = std::stoi(value) != 0;
            else if (key == "recent_location") {
                std::string location;
                std::istringstream parser(value);
                if (parser >> std::quoted(location) && !location.empty() && recentLocations.size() < 5)
                    recentLocations.push_back(std::move(location));
            }
            else if (key == "renderer") {
                preferredSoftware = value == "software";
                rendererConfigured = true;
            }
            else if (key == "last_file") {
                std::istringstream parser(value);
                parser >> std::quoted(lastFile);
            }
            else if (key == "workspace") {
                std::istringstream parser(value);
                parser >> std::quoted(savedWorkspace);
            }
        } catch (const std::exception&) {
        }
    }
    if (filePath.empty() && restoreLastFile) filePath = lastFile;
    if (!savedWorkspace.empty()) {
        std::error_code workspaceError;
        std::filesystem::path candidate = std::filesystem::u8path(savedWorkspace);
        if (std::filesystem::is_directory(candidate, workspaceError)) workspaceRoot = std::move(candidate);
    }
    if (!rendererConfigured) preferredSoftware = x11Only;
    if (!backendExplicit && rendererConfigured) x11Only = preferredSoftware;
#if !EDITOR_ENABLE_OPENGL
    preferredSoftware = true;
#endif
}

void Editor::savePreferences() const {
    const std::filesystem::path path = preferencesFilePath();
    if (path.empty()) return;
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error) return;
    std::ofstream output(path, std::ios::trunc);
    if (!output) return;
    const int primaryTerminalFontSize = extraTerminalSessionActive ? extraTerminalSession.fontSize : terminalFontSize;
    const int extraFontSize = extraTerminalSessionActive ? terminalFontSize : extraTerminalSession.fontSize;
    output << "font_size=" << fontSize << '\n'
           << "tab_width=" << tabWidth << '\n'
           << "blink_enabled=" << int(blinkEnabled) << '\n'
           << "highlight_line=" << int(highlightLine) << '\n'
           << "ui_zoom=" << uiZoomPercent << '\n'
           << "ui_font_size=" << uiFontSize << '\n'
           << "terminal_font_size=" << primaryTerminalFontSize << '\n'
           << "extra_terminal_font_size=" << extraFontSize << '\n'
           << "caret_width=" << caretWidth << '\n'
           << "scrollbar_width=" << scrollbarWidth << '\n'
           << "text_padding=" << textPadding << '\n'
           << "line_numbers=" << int(lineNumbers) << '\n'
           << "internal_file_dialog=" << int(internalFileDialog) << '\n'
           << "explorer_on_right=" << int(explorerOnRight) << '\n'
           << "three_column_layout=" << int(threeColumnLayout) << '\n'
           << "renderer=" << (preferredSoftware ? "software" : "opengl") << '\n'
           << "workspace=" << std::quoted(workspaceRoot.u8string()) << '\n'
           << "last_file=" << std::quoted(filePath) << '\n';
    for (const auto& location : recentLocations) output << "recent_location=" << std::quoted(location) << '\n';
}

bool Editor::initializeWindow() {
    auto initStart = Clock::now();
    if (!initializeNativeWindow()) return false;
    windowInitDuration = elapsed(initStart);
    windowShownAt = Clock::now();
#ifndef _WIN32
    ensureTerminalFontCache(terminalFontSize);
    if (threeColumnLayout) ensureTerminalFontCache(extraTerminalSession.fontSize);
    if (terminalVisible && !startTerminalShell()) terminalOutput.emplace_back("Unable to start Bash");
    if (threeColumnLayout && !startExtraTerminalShell()) extraTerminalSession.output.emplace_back("Unable to start Bash");
#endif
    return true;
}

double Editor::elapsed(Clock::time_point from) {
    return duration<double, std::milli>(Clock::now() - from).count();
}

