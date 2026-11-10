#include "editor.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <sys/wait.h>
#include <utility>

void Editor::openFile() {
    if (internalFileDialog) { startFileDialog(false); return; }
    static const char* commands[] = {
        "zenity --file-selection --title=Open 2>/dev/null",
        "kdialog --getopenfilename \"$HOME\" 2>/dev/null",
    };
    bool picked = false, available = false;
    std::string path;
    for (const char* command : commands) {
        FILE* pipe = popen(command, "r");
        if (!pipe) continue;
        char chunk[512];
        std::string out;
        while (std::fgets(chunk, sizeof(chunk), pipe)) out += chunk;
        int status = pclose(pipe);
        if (WIFEXITED(status) && WEXITSTATUS(status) == 127) continue;
        available = true;
        while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
        if (WEXITSTATUS(status) == 0 && !out.empty()) {
            path = out;
            picked = true;
        }
        break;
    }
    if (!available) {
        startFileDialog(false);
    } else if (picked) {
        openDocument(path);
    }
    dirty = true;
}

void Editor::saveAs() {
    if (internalFileDialog) { startFileDialog(false, true); return; }
    static const char* commands[] = {
        "zenity --file-selection --save --confirm-overwrite --title='Save As' 2>/dev/null",
        "kdialog --getsavefilename \"$HOME/untitled.txt\" 2>/dev/null",
    };
    bool picked = false, available = false;
    std::string path;
    for (const char* command : commands) {
        FILE* pipe = popen(command, "r");
        if (!pipe) continue;
        char buffer[512];
        std::string output;
        while (std::fgets(buffer, sizeof(buffer), pipe)) output += buffer;
        int status = pclose(pipe);
        if (WIFEXITED(status) && WEXITSTATUS(status) == 127) continue;
        available = true;
        while (!output.empty() && (output.back() == '\n' || output.back() == '\r')) output.pop_back();
        if (WIFEXITED(status) && WEXITSTATUS(status) == 0 && !output.empty()) {
            path = std::move(output);
            picked = true;
        }
        break;
    }
    if (!available) startFileDialog(false, true);
    else if (picked) {
        filePath = std::move(path);
        saveFile();
    }
    dirty = true;
}

void Editor::openFolder() {
    if (internalFileDialog) { startFileDialog(true); return; }
    static const char* commands[] = {
        "zenity --file-selection --directory --title='Open Folder' 2>/dev/null",
        "kdialog --getexistingdirectory \"$HOME\" 2>/dev/null",
    };
    bool available = false;
    for (const char* command : commands) {
        FILE* pipe = popen(command, "r");
        if (!pipe) continue;
        char buffer[512];
        std::string path;
        while (std::fgets(buffer, sizeof(buffer), pipe)) path += buffer;
        int status = pclose(pipe);
        if (WIFEXITED(status) && WEXITSTATUS(status) == 127) continue;
        available = true;
        while (!path.empty() && (path.back() == '\n' || path.back() == '\r')) path.pop_back();
        if (WIFEXITED(status) && WEXITSTATUS(status) == 0 && !path.empty()) setWorkspaceFolder(path);
        break;
    }
    if (!available) {
        startFileDialog(true);
    }
    dirty = true;
}

bool Editor::loadFile() {
    savePreferences();
    FILE* file = std::fopen(filePath.c_str(), "rb");
    if (!file) return false;
    lines.clear();
    char* buffer = nullptr;
    size_t capacity = 0;
    while (getline(&buffer, &capacity, file) != -1) {
        std::string line(buffer);
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
        lines.push_back(std::move(line));
    }
    std::free(buffer);
    std::fclose(file);
    if (lines.empty()) lines.emplace_back();
    horizontalScroll = 0;
    horizontalExtentDirty = true;
    return true;
}

void Editor::saveFile() {
    if (filePath.empty()) filePath = "untitled.txt";
    FILE* file = std::fopen(filePath.c_str(), "wb");
    if (!file) {
        std::perror("save");
        return;
    }
    for (const auto& line : lines) std::fprintf(file, "%s\n", line.c_str());
    std::fclose(file);
    std::printf("Saved %s\n", filePath.c_str());
    title = "Lazy Text Editor - " + filePath;
    captureActiveTab();
    updateWindowTitle();
    refreshExplorer();
}
