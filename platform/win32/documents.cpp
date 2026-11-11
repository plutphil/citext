#include "editor.h"
#include <commdlg.h>
#include <objbase.h>
#include <shlobj.h>
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>

void Editor::openFile() {
    if (internalFileDialog) { startFileDialog(false); return; }
    wchar_t selectedPath[32768]{};
    if (!filePath.empty())
        MultiByteToWideChar(CP_UTF8, 0, filePath.c_str(), -1, selectedPath, int(std::size(selectedPath)));
    static wchar_t filter[] = L"Text files\0*.txt\0All files\0*.*\0\0";
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = window;
    dialog.lpstrFilter = filter;
    dialog.lpstrFile = selectedPath;
    dialog.nMaxFile = DWORD(std::size(selectedPath));
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    if (GetOpenFileNameW(&dialog)) {
        int utf8Count = WideCharToMultiByte(CP_UTF8, 0, selectedPath, -1, nullptr, 0, nullptr, nullptr);
        if (utf8Count > 0) {
            std::string selectedUtf8(size_t(utf8Count), '\0');
            if (!WideCharToMultiByte(CP_UTF8, 0, selectedPath, -1, selectedUtf8.data(), utf8Count, nullptr, nullptr)) {
                dirty = true;
                return;
            }
            selectedUtf8.resize(size_t(utf8Count - 1));
            openDocument(selectedUtf8);
        }
    }
    dirty = true;
}

void Editor::saveAs() {
    if (internalFileDialog) { startFileDialog(false, true); return; }
    std::wstring initial = filePath.empty() ? L"untitled.txt" : std::filesystem::u8path(filePath).wstring();
    wchar_t selectedPath[32768]{};
    std::copy_n(initial.begin(), std::min(initial.size(), std::size(selectedPath) - 1), selectedPath);
    static wchar_t filter[] = L"Text files\0*.txt\0All files\0*.*\0\0";
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = window;
    dialog.lpstrFilter = filter;
    dialog.lpstrFile = selectedPath;
    dialog.nMaxFile = DWORD(std::size(selectedPath));
    dialog.Flags = OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT;
    if (GetSaveFileNameW(&dialog)) {
        int utf8Count = WideCharToMultiByte(CP_UTF8, 0, selectedPath, -1, nullptr, 0, nullptr, nullptr);
        if (utf8Count > 0) {
            std::string selectedUtf8(size_t(utf8Count), '\0');
            if (WideCharToMultiByte(CP_UTF8, 0, selectedPath, -1, selectedUtf8.data(), utf8Count, nullptr, nullptr)) {
                selectedUtf8.resize(size_t(utf8Count - 1));
                filePath = std::move(selectedUtf8);
                saveFile();
            } else {
                std::fprintf(stderr, "Could not convert selected save path to UTF-8\n");
            }
        }
    }
    dirty = true;
}

void Editor::openFolder() {
    if (internalFileDialog) { startFileDialog(true); return; }
    BROWSEINFOW browse{};
    browse.hwndOwner = window;
    browse.lpszTitle = L"Select a workspace folder";
    browse.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE selected = SHBrowseForFolderW(&browse);
    if (selected) {
        wchar_t widePath[MAX_PATH]{};
        if (SHGetPathFromIDListW(selected, widePath)) {
            int count = WideCharToMultiByte(CP_UTF8, 0, widePath, -1, nullptr, 0, nullptr, nullptr);
            if (count > 1) {
                std::string path(size_t(count), '\0');
                if (WideCharToMultiByte(CP_UTF8, 0, widePath, -1, path.data(), count, nullptr, nullptr)) {
                    path.resize(size_t(count - 1));
                    setWorkspaceFolder(path);
                }
            }
        }
        CoTaskMemFree(selected);
    }
    dirty = true;
}

bool Editor::loadFile() {
    savePreferences();
    std::ifstream file(std::filesystem::u8path(filePath), std::ios::binary);
    if (!file) return false;
    lines.clear();
    std::string line;
    while (std::getline(file, line)) {
        while (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(std::move(line));
    }
    if (lines.empty()) lines.emplace_back();
    horizontalScroll = 0;
    horizontalExtentDirty = true;
    return true;
}

void Editor::saveFile() {
    if (filePath.empty()) filePath = "untitled.txt";
    std::ofstream file(std::filesystem::u8path(filePath), std::ios::binary);
    if (!file) {
        std::fprintf(stderr, "Could not save %s\n", filePath.c_str());
        return;
    }
    for (const auto& line : lines) {
        file.write(line.data(), std::streamsize(line.size()));
        file.put('\n');
    }
    if (!file) {
        std::fprintf(stderr, "Could not save %s\n", filePath.c_str());
        return;
    }
    std::printf("Saved %s\n", filePath.c_str());
    title = "Lazy Text Editor - " + filePath;
    captureActiveTab();
    updateWindowTitle();
    refreshExplorer();
}
