#include "editor.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <sstream>
#ifdef _WIN32
#include <shlobj.h>
#endif

int Editor::fileDialogWidth() const { return std::max(1, std::min(scaleUi(760), width - scaleUi(24))); }
int Editor::fileDialogHeight() const { return std::max(1, std::min(scaleUi(540), height - scaleUi(24))); }
int Editor::fileDialogLeft() const { return (width - fileDialogWidth()) / 2; }
int Editor::fileDialogTop() const { return (height - fileDialogHeight()) / 2; }
int Editor::fileDialogRows() const {
    return std::max(1, (fileDialogHeight() - scaleUi(fileDialogSave ? 180 : 140)) / scaleUi(28));
}

void Editor::startFileDialog(bool folder, bool save) {
    fileDialogFolder = folder;
    fileDialogSave = save;
    fileDialogName.clear();
    if (save) {
        fileDialogName = filePath.empty() ? "untitled.txt" : std::filesystem::u8path(filePath).filename().u8string();
    }
    fileDialogPlaces.clear();
#ifdef _WIN32
    const char* home = std::getenv("USERPROFILE");
#else
    const char* home = std::getenv("HOME");
#endif
    if (home && *home) {
        auto homePath = std::filesystem::u8path(home);
        fileDialogPlaces.push_back({"Home", homePath});
        fileDialogPlaces.push_back({"Documents", homePath / "Documents"});
        fileDialogPlaces.push_back({"Desktop", homePath / "Desktop"});
        fileDialogPlaces.push_back({"Downloads", homePath / "Downloads"});
    }
    for (const auto& recent : recentLocations)
        fileDialogPlaces.push_back({"Recent: " + std::filesystem::u8path(recent).filename().u8string(),
                                    std::filesystem::u8path(recent)});
    mode = Mode::FileDialog;
    fileDialogError.clear();
    std::filesystem::path initial = workspaceRoot.empty() && home && *home
        ? std::filesystem::u8path(home) : workspaceRoot;
    if (save && !filePath.empty()) initial = std::filesystem::u8path(filePath).parent_path();
    navigateFileDialog(initial);
}

void Editor::navigateFileDialog(const std::filesystem::path& path) {
    if (path.empty()) return;
    fileDialogPending = path;
    fileDialogError.clear();
    fileDialogEntries.clear();
    fileDialogSelected = fileDialogScroll = 0;
    dirty = true;
    if (fileDialogTask.valid()) return;
    auto requested = fileDialogPending;
    fileDialogPending.clear();
    auto places = fileDialogPlaces;
#ifndef _WIN32
    const char* configHome = std::getenv("XDG_CONFIG_HOME");
    const char* home = std::getenv("HOME");
    std::filesystem::path userDirs = configHome && *configHome ? std::filesystem::u8path(configHome) :
        (home && *home ? std::filesystem::u8path(home) / ".config" : std::filesystem::path());
    std::string homeValue = home ? home : "";
#endif
    fileDialogTask = std::async(std::launch::async, [requested, places
#ifndef _WIN32
                                                    , userDirs, homeValue
#endif
                                                    ]() mutable {
        FileDialogResult result;
        result.places = std::move(places);
    #ifdef _WIN32
        for (const auto& known : {std::pair<const char*, int>{"Documents", CSIDL_PERSONAL},
                      {"Desktop", CSIDL_DESKTOPDIRECTORY}}) {
            wchar_t path[MAX_PATH]{};
            if (SUCCEEDED(SHGetFolderPathW(nullptr, known.second, nullptr, SHGFP_TYPE_CURRENT, path))) {
            auto found = std::find_if(result.places.begin(), result.places.end(),
                          [&](const auto& place) { return place.first == known.first; });
            if (found != result.places.end()) found->second = std::filesystem::path(path);
            else result.places.push_back({known.first, std::filesystem::path(path)});
            }
        }
    #else
        if (!userDirs.empty()) {
            std::ifstream config(userDirs / "user-dirs.dirs");
            std::string line;
            while (std::getline(config, line)) {
                const auto separator = line.find('=');
                if (separator == std::string::npos) continue;
                std::string name = line.substr(0, separator);
                const char* label = name == "XDG_DOCUMENTS_DIR" ? "Documents" :
                                    name == "XDG_DESKTOP_DIR" ? "Desktop" :
                                    name == "XDG_DOWNLOAD_DIR" ? "Downloads" : nullptr;
                if (!label) continue;
                std::string value;
                std::istringstream parser(line.substr(separator + 1));
                if (!(parser >> std::quoted(value))) continue;
                if (value.compare(0, 5, "$HOME") == 0) value.replace(0, 5, homeValue);
                auto path = std::filesystem::u8path(value);
                if (!path.is_absolute()) continue;
                for (auto& place : result.places)
                    if (place.first == label) place.second = path;
            }
        }
#endif
        std::error_code error;
        result.path = std::filesystem::absolute(requested, error).lexically_normal();
        if (error) { result.error = error.message(); return result; }
        std::filesystem::directory_iterator iterator(result.path, error), end;
        while (!error && iterator != end) {
            std::error_code itemError;
            bool directory = iterator->is_directory(itemError);
            if (!itemError) result.entries.push_back({iterator->path(), directory});
            iterator.increment(error);
        }
        if (error) { result.error = error.message(); result.entries.clear(); return result; }
        std::sort(result.entries.begin(), result.entries.end(), [](const auto& left, const auto& right) {
            if (left.directory != right.directory) return left.directory;
            return left.path.filename().u8string() < right.path.filename().u8string();
        });
        return result;
    });
}

void Editor::pollFileDialog() {
    if (!fileDialogTask.valid() || fileDialogTask.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    FileDialogResult result = fileDialogTask.get();
    if (!fileDialogPending.empty()) {
        auto pending = fileDialogPending;
        fileDialogPending.clear();
        navigateFileDialog(pending);
        return;
    }
    if (mode != Mode::FileDialog) return;
    if (result.accepted && result.error.empty()) {
        if (result.folder) {
            workspaceRoot = result.path;
            expandedExplorerFolders.clear();
            explorerScroll = 0;
            explorerItems = std::move(result.explorerEntries);
        } else {
            const std::string selected = result.path.u8string();
            captureActiveTab();
            size_t existing = tabs.size();
            for (size_t index = 0; index < tabs.size(); ++index)
                if (tabs[index].filePath == selected) { existing = index; break; }
            if (existing < tabs.size()) restoreTab(existing);
            else {
                bool replaceBlank = tabs.size() == 1 && tabs[0].filePath.empty() &&
                                    tabs[0].lines.size() == 1 && tabs[0].lines[0].empty();
                DocumentTab tab;
                tab.filePath = selected;
                tab.lines = std::move(result.lines);
                if (replaceBlank) tabs[0] = std::move(tab);
                else tabs.push_back(std::move(tab));
                restoreTab(replaceBlank ? 0 : tabs.size() - 1);
            }
        }
        std::string recent = (result.folder ? result.path : result.path.parent_path()).u8string();
        recentLocations.erase(std::remove(recentLocations.begin(), recentLocations.end(), recent), recentLocations.end());
        recentLocations.insert(recentLocations.begin(), recent);
        if (recentLocations.size() > 5) recentLocations.resize(5);
        savePreferences();
        mode = Mode::Normal;
        dirty = true;
        return;
    }
    if (result.error.empty()) {
        fileDialogPath = std::move(result.path);
        fileDialogEntries = std::move(result.entries);
        fileDialogPlaces = std::move(result.places);
    } else fileDialogError = std::move(result.error);
    dirty = true;
}

void Editor::activateFileDialogEntry(size_t index) {
    if (index >= fileDialogEntries.size()) return;
    fileDialogSelected = index;
    if (fileDialogEntries[index].directory) navigateFileDialog(fileDialogEntries[index].path);
    else if (fileDialogSave) {
        fileDialogName = fileDialogEntries[index].path.filename().u8string();
        dirty = true;
    } else if (!fileDialogFolder) acceptFileDialog();
}

void Editor::acceptFileDialog() {
    if (fileDialogTask.valid() || fileDialogPath.empty() || !fileDialogError.empty()) return;
    if (fileDialogSave) {
        if (fileDialogName.empty()) return;
        filePath = (fileDialogPath / std::filesystem::u8path(fileDialogName)).u8string();
        mode = Mode::Normal;
        saveFile();
        dirty = true;
        return;
    }
    std::filesystem::path chosen = fileDialogPath;
    if (!fileDialogFolder) {
        if (fileDialogSelected >= fileDialogEntries.size()) return;
        const auto& entry = fileDialogEntries[fileDialogSelected];
        if (entry.directory) { navigateFileDialog(entry.path); return; }
        chosen = entry.path;
    }
    bool folder = fileDialogFolder;
    fileDialogError.clear();
    fileDialogTask = std::async(std::launch::async, [chosen, folder] {
        FileDialogResult result;
        result.path = chosen;
        result.accepted = true;
        result.folder = folder;
        if (folder) {
            std::error_code error;
            auto canonical = std::filesystem::weakly_canonical(chosen, error);
            if (!error) result.path = std::move(canonical);
            error.clear();
            std::filesystem::directory_iterator iterator(result.path, std::filesystem::directory_options::skip_permission_denied, error), end;
            while (!error && iterator != end) {
                std::error_code itemError;
                bool symlink = iterator->is_symlink(itemError);
                bool directory = !itemError && iterator->is_directory(itemError);
                if (!itemError && !symlink) result.explorerEntries.push_back({iterator->path(), 0, directory});
                iterator.increment(error);
            }
            if (error) result.error = error.message();
            std::sort(result.explorerEntries.begin(), result.explorerEntries.end(), [](const auto& left, const auto& right) {
                if (left.directory != right.directory) return left.directory;
                return left.path.filename().u8string() < right.path.filename().u8string();
            });
        } else {
            std::ifstream input(chosen, std::ios::binary);
            if (!input) result.error = "Cannot open file";
            else {
                std::string line;
                while (std::getline(input, line)) {
                    while (!line.empty() && line.back() == '\r') line.pop_back();
                    result.lines.push_back(std::move(line));
                }
                if (input.bad()) result.error = "Cannot read file";
                if (result.lines.empty()) result.lines.emplace_back();
            }
        }
        return result;
    });
    dirty = true;
}