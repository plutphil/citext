#include "editor.h"
#include <cstdio>
#include <string>
#include <utility>

bool Editor::handleTerminalKey(const EditorKeyEvent& event) {
    EditorKey key = event.key;
    bool control = event.control;
    bool shift = event.shift;
    partialRedrawPanel = extraTerminalSessionActive ? PanelRedraw::ExtraTerminal : PanelRedraw::Terminal;
    dirty = true;
    if (control && shift && key == static_cast<EditorKey>('C')) {
        copyTerminalSelection();
    } else if (control && shift && key == static_cast<EditorKey>('V')) {
        clipboardPasteToTerminal = true;
        pasteClipboard();
    } else if (key == EditorKey::Escape) {
        terminalFocused = false;
    } else if (key == EditorKey::Enter) {
        runTerminalCommand();
    } else if (key == EditorKey::Backspace) {
        if (!terminalInput.empty()) terminalInput.pop_back();
    } else {
        for (unsigned char character : event.text)
            if (character >= 32 && character != 127) {
                terminalInput.push_back(char(character));
            }
    }
    return true;
}

void Editor::resizeTerminal() {}
void Editor::resizeExtraTerminal() {}

bool Editor::handleExtraTerminalKey(const EditorKeyEvent& event) {
    if (event.key == EditorKey::Escape) {
        extraTerminalFocused = false;
        return true;
    }
    if (event.control && event.shift && event.key == static_cast<EditorKey>('V'))
        clipboardPasteToExtraTerminal = true;
    bool handled = false;
    withExtraTerminalSession([&] { handled = handleTerminalKey(event); });
    return handled;
}

void Editor::runTerminalCommand() {
    std::string command = terminalInput;
    terminalInput.clear();
    terminalScroll = 0;
    if (command.empty()) return;
    terminalOutput.push_back("> " + command);
    std::string shellCommand = "cd /d \"" + workspaceRoot.u8string() + "\" && " + command + " 2>&1";
    FILE* pipe = _popen(shellCommand.c_str(), "r");
    if (!pipe) {
        terminalOutput.emplace_back("Unable to start command");
    } else {
        char buffer[512];
        while (std::fgets(buffer, sizeof(buffer), pipe)) {
            std::string output(buffer);
            while (!output.empty() && (output.back() == '\n' || output.back() == '\r')) output.pop_back();
            if (output.size() > 120) output.resize(120);
            terminalOutput.push_back(std::move(output));
        }
        int status = _pclose(pipe);
        terminalOutput.push_back("[exit " + std::to_string(status) + "]");
    }
    if (terminalOutput.size() > 100)
        terminalOutput.erase(terminalOutput.begin(), terminalOutput.begin() + (terminalOutput.size() - 100));
    terminalFocused = true;
}
