#include "editor.h"
#include <algorithm>
#include <filesystem>
#include <functional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

void Editor::captureActiveTab() {
    if (activeTab >= tabs.size()) return;
    DocumentTab& tab = tabs[activeTab];
    tab.filePath = filePath;
    tab.lines = lines;
    tab.cursorLine = cursorLine;
    tab.cursorColumn = cursorColumn;
    tab.scroll = scroll;
    tab.horizontalScroll = horizontalScroll;
    tab.selectionAnchorLine = selectionAnchorLine;
    tab.selectionAnchorColumn = selectionAnchorColumn;
    tab.selectionActive = selectionActive;
}

void Editor::adjustTabScroll() {
    if (tabs.empty()) {
        tabScroll = 0;
        return;
    }
    size_t visible = visibleTabCount();
    size_t maxScroll = tabs.size() > visible ? tabs.size() - visible : 0;
    tabScroll = std::min(tabScroll, maxScroll);
    if (activeTab < tabScroll) tabScroll = activeTab;
    else if (activeTab >= tabScroll + visible) tabScroll = activeTab - visible + 1;
}

void Editor::restoreTab(size_t index) {
    if (index >= tabs.size()) return;
    if (activeTab != index) captureActiveTab();
    activeTab = index;
    const DocumentTab& tab = tabs[index];
    filePath = tab.filePath;
    lines = tab.lines.empty() ? std::vector<std::string>{""} : tab.lines;
    cursorLine = std::min(tab.cursorLine, lines.size() - 1);
    cursorColumn = std::min(tab.cursorColumn, lines[cursorLine].size());
    scroll = std::min(tab.scroll, maxScroll());
    horizontalScroll = tab.horizontalScroll;
    selectionAnchorLine = std::min(tab.selectionAnchorLine, lines.size() - 1);
    selectionAnchorColumn = std::min(tab.selectionAnchorColumn, lines[selectionAnchorLine].size());
    selectionActive = tab.selectionActive;
    terminalFocused = false;
    horizontalExtentDirty = true;
    title = filePath.empty() ? "Lazy Text Editor" : "Lazy Text Editor - " + filePath;
    adjustTabScroll();
    updateWindowTitle();
    dirty = true;
}

void Editor::closeTab(size_t index) {
    if (index >= tabs.size()) return;
    hoveredTabClose = -1;
    captureActiveTab();
    tabs.erase(tabs.begin() + index);
    if (tabs.empty()) {
        DocumentTab blankTab;
        blankTab.lines.emplace_back("");
        tabs.push_back(std::move(blankTab));
        activeTab = 0;
    } else if (index < activeTab) {
        --activeTab;
    } else if (index == activeTab) {
        activeTab = std::min(index, tabs.size() - 1);
    }
    restoreTab(activeTab);
}

bool Editor::openDocument(const std::string& path) {
    if (path.empty()) return false;
    std::error_code error;
    std::filesystem::path target = std::filesystem::u8path(path);
    if (target.is_relative()) target = std::filesystem::absolute(target, error);
    if (!error) target = target.lexically_normal();
    const std::string normalizedPath = target.u8string();
    auto keyFor = [](const std::string& value) {
        std::error_code pathError;
        std::filesystem::path candidate = std::filesystem::u8path(value);
        if (candidate.is_relative()) candidate = std::filesystem::absolute(candidate, pathError);
        return (pathError ? candidate : candidate.lexically_normal()).u8string();
    };
    captureActiveTab();
    for (size_t index = 0; index < tabs.size(); ++index) {
        if (!tabs[index].filePath.empty() && keyFor(tabs[index].filePath) == normalizedPath) {
            restoreTab(index);
            return true;
        }
    }

    bool replaceBlank = tabs.size() == 1 && tabs[0].filePath.empty() &&
                        tabs[0].lines.size() == 1 && tabs[0].lines[0].empty();
    const std::string previousPath = filePath;
    const std::vector<std::string> previousLines = lines;
    filePath = normalizedPath;
    if (!loadFile()) {
        filePath = previousPath;
        lines = previousLines;
        return false;
    }
    cursorLine = cursorColumn = scroll = 0;
    horizontalScroll = 0;
    selectionAnchorLine = selectionAnchorColumn = 0;
    selectionActive = false;
    terminalFocused = false;
    DocumentTab tab;
    tab.filePath = filePath;
    tab.lines = lines;
    if (replaceBlank) tabs[activeTab] = std::move(tab);
    else {
        tabs.push_back(std::move(tab));
        activeTab = tabs.size() - 1;
    }
    title = "Lazy Text Editor - " + filePath;
    explorerScroll = 0;
    refreshExplorer();
    adjustTabScroll();
    updateWindowTitle();
    savePreferences();
    dirty = true;
    return true;
}

bool Editor::setWorkspaceFolder(const std::string& path) {
    if (path.empty()) return false;
    std::error_code error;
    std::filesystem::path selected = std::filesystem::u8path(path);
    if (selected.is_relative()) selected = std::filesystem::absolute(selected, error);
    if (error || !std::filesystem::is_directory(selected, error) || error) return false;
    std::filesystem::path canonical = std::filesystem::weakly_canonical(selected, error);
    workspaceRoot = error ? selected.lexically_normal() : std::move(canonical);
    expandedExplorerFolders.clear();
    explorerScroll = 0;
    refreshExplorer();
    savePreferences();
    dirty = true;
    return true;
}

void Editor::refreshExplorer() {
    explorerItems.clear();
    if (workspaceRoot.empty()) return;
    std::function<void(const std::filesystem::path&, int)> appendChildren;
    appendChildren = [&](const std::filesystem::path& directory, int depth) {
        std::vector<std::filesystem::directory_entry> entries;
        std::error_code error;
        std::filesystem::directory_iterator entry(directory,
            std::filesystem::directory_options::skip_permission_denied, error);
        const std::filesystem::directory_iterator end;
        while (!error && entry != end) {
            std::error_code entryError;
            if (!entry->is_symlink(entryError) && !entryError) entries.push_back(*entry);
            entry.increment(error);
        }
        std::sort(entries.begin(), entries.end(), [](const auto& left, const auto& right) {
            std::error_code leftError, rightError;
            bool leftDirectory = left.is_directory(leftError);
            bool rightDirectory = right.is_directory(rightError);
            if (leftDirectory != rightDirectory) return leftDirectory;
            return left.path().filename().u8string() < right.path().filename().u8string();
        });
        for (const auto& child : entries) {
            std::error_code childError;
            bool directoryChild = child.is_directory(childError);
            if (childError) continue;
            explorerItems.push_back({child.path(), depth, directoryChild});
            std::string key = child.path().lexically_normal().u8string();
            if (directoryChild && expandedExplorerFolders.count(key)) appendChildren(child.path(), depth + 1);
        }
    };
    appendChildren(workspaceRoot, 0);
    explorerScroll = std::min(explorerScroll, maxExplorerScroll());
}

void Editor::activateExplorerEntry(int row) {
    size_t index = explorerScroll + size_t(row);
    if (index >= explorerItems.size()) return;
    const ExplorerItem item = explorerItems[index];
    if (item.directory) {
        std::string key = item.path.lexically_normal().u8string();
        if (expandedExplorerFolders.erase(key) == 0) expandedExplorerFolders.insert(std::move(key));
        refreshExplorer();
        partialRedrawPanel = PanelRedraw::Explorer;
        return;
    }
    openDocument(item.path.u8string());
}
