#include "editor.h"
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <signal.h>
#include <string>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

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
        writeTerminalInput("\x1b");
    } else if (key == EditorKey::Enter) {
        runTerminalCommand();
    } else if (key == EditorKey::Backspace) {
        if (!terminalInput.empty()) terminalInput.pop_back();
        writeTerminalInput("\x7f");
    } else {
        if (control && key >= static_cast<EditorKey>('A') && key <= static_cast<EditorKey>('Z')) {
            char controlCharacter = char(static_cast<unsigned int>(key) - static_cast<unsigned int>('A') + 1);
            writeTerminalInput(std::string(1, controlCharacter));
            if (controlCharacter == 3) terminalInput.clear();
            return true;
        }
        switch (key) {
            case EditorKey::Tab: writeTerminalInput(shift ? "\x1b[Z" : "\t"); return true;
            case EditorKey::Left: writeTerminalInput("\x1b[D"); return true;
            case EditorKey::Right: writeTerminalInput("\x1b[C"); return true;
            case EditorKey::Up: writeTerminalInput("\x1b[A"); return true;
            case EditorKey::Down: writeTerminalInput("\x1b[B"); return true;
            case EditorKey::Home: writeTerminalInput("\x1b[H"); return true;
            case EditorKey::End: writeTerminalInput("\x1b[F"); return true;
            case EditorKey::Delete: writeTerminalInput("\x1b[3~"); return true;
            default: break;
        }
        for (unsigned char character : event.text)
            if (character >= 32 && character != 127) {
                terminalInput.push_back(char(character));
                writeTerminalInput(std::string(1, char(character)));
            }
    }
    return true;
}

void Editor::runTerminalCommand() {
    std::string command = terminalInput;
    terminalInput.clear();
    terminalScroll = 0;
    if (!startTerminalShell()) terminalOutput.emplace_back("Unable to start Bash");
    writeTerminalInput("\r");
    if (terminalOutput.size() > 100)
        terminalOutput.erase(terminalOutput.begin(), terminalOutput.begin() + (terminalOutput.size() - 100));
    terminalFocused = true;
}

bool Editor::startTerminalShell() {
    if (terminalMasterFd >= 0) return true;
    if (!ensureTerminalFontCache(activeTerminalFontSize())) return false;
    int master = posix_openpt(O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if (master < 0 || grantpt(master) != 0 || unlockpt(master) != 0) {
        if (master >= 0) close(master);
        return false;
    }
    char* slaveName = ptsname(master);
    if (!slaveName) {
        close(master);
        return false;
    }
    winsize initialSize{};
    initialSize.ws_row = static_cast<unsigned short>(std::clamp(terminalVisibleRows(), 1, 200));
    initialSize.ws_col = static_cast<unsigned short>(terminalColumns());
    if (ioctl(master, TIOCSWINSZ, &initialSize) != 0) {
        close(master);
        return false;
    }
    pid_t child = fork();
    if (child < 0) {
        close(master);
        return false;
    }
    if (child == 0) {
        setsid();
        int slave = open(slaveName, O_RDWR);
        if (slave < 0 || ioctl(slave, TIOCSCTTY, 0) != 0) _exit(127);
        dup2(slave, STDIN_FILENO);
        dup2(slave, STDOUT_FILENO);
        dup2(slave, STDERR_FILENO);
        if (slave > STDERR_FILENO) close(slave);
        close(master);
        if (!workspaceRoot.empty()) chdir(workspaceRoot.c_str());
        setenv("TERM", "xterm-256color", 1);
        setenv("COLORTERM", "truecolor", 1);
        execlp("bash", "bash", "-i", static_cast<char*>(nullptr));
        _exit(127);
    }
    terminalMasterFd = master;
    terminalShellPid = int(child);
    resizeTerminal();
    return true;
}

void Editor::resizeTerminal() {
    if (!extraTerminalSessionActive) resizeExtraTerminal();
    if (terminalMasterFd < 0) return;
    const unsigned short rows = static_cast<unsigned short>(std::clamp(terminalVisibleRows(), 1, 200));
    const unsigned short columns = static_cast<unsigned short>(terminalColumns());
    winsize size{};
    size.ws_row = rows;
    size.ws_col = columns;
    if (ioctl(terminalMasterFd, TIOCSWINSZ, &size) == 0) {
        if (terminalScreenMode) enterTerminalScreen();
    }
}

bool Editor::startExtraTerminalShell() {
    bool started = false;
    withExtraTerminalSession([&] { started = startTerminalShell(); });
    return started;
}

void Editor::resizeExtraTerminal() {
    withExtraTerminalSession([&] { resizeTerminal(); });
}

void Editor::writeExtraTerminalInput(const std::string& input) {
    withExtraTerminalSession([&] { writeTerminalInput(input); });
}

void Editor::flushExtraTerminalInput() {
    withExtraTerminalSession([&] { flushTerminalInput(); });
}

void Editor::pollExtraTerminalOutput() {
    withExtraTerminalSession([&] { pollTerminalOutput(); });
}

void Editor::stopExtraTerminalShell() {
    withExtraTerminalSession([&] { stopTerminalShell(); });
}

bool Editor::handleExtraTerminalKey(const EditorKeyEvent& event) {
    if (event.control && event.shift && event.key == static_cast<EditorKey>('V'))
        clipboardPasteToExtraTerminal = true;
    bool handled = false;
    withExtraTerminalSession([&] { handled = handleTerminalKey(event); });
    return handled;
}

void Editor::writeTerminalInput(const std::string& input) {
    if (!startTerminalShell()) {
        terminalOutput.emplace_back("Unable to start Bash");
        return;
    }
    terminalPendingInput += input;
    flushTerminalInput();
}

void Editor::flushTerminalInput() {
    size_t written = 0;
    while (terminalMasterFd >= 0 && written < terminalPendingInput.size()) {
        ssize_t result = write(terminalMasterFd, terminalPendingInput.data() + written,
                               terminalPendingInput.size() - written);
        if (result > 0) written += size_t(result);
        else if (result < 0 && errno == EINTR) continue;
        else break;
    }
    if (written > 0) terminalPendingInput.erase(0, written);
}

void Editor::pollTerminalOutput() {
    if (terminalMasterFd < 0) return;
    char buffer[1024];
    bool changed = false;
    for (;;) {
        ssize_t count = read(terminalMasterFd, buffer, sizeof(buffer));
        if (count < 0 && errno == EINTR) continue;
        if (count == 0 || (count < 0 && errno == EIO)) {
            close(terminalMasterFd);
            terminalMasterFd = -1;
            int status = 0;
            if (terminalShellPid > 0) {
                pid_t result = waitpid(pid_t(terminalShellPid), &status, WNOHANG);
                if (result == 0) {
                    kill(pid_t(terminalShellPid), SIGTERM);
                    while (waitpid(pid_t(terminalShellPid), &status, 0) < 0 && errno == EINTR) {}
                }
            }
            terminalShellPid = -1;
            resetTerminalMouse();
            changed = true;
            break;
        }
        if (count < 0) break;
        changed = true;
        for (ssize_t index = 0; index < count; ++index) {
            unsigned char character = static_cast<unsigned char>(buffer[index]);
            if (terminalEscapeState == 1) {
                if (character == '[') {
                    terminalEscapeSequence.clear();
                    terminalEscapeState = 2;
                }
                else if (character == ']') {
                    terminalEscapeSequence.clear();
                    terminalEscapeState = 3;
                } else if (character == '(' || character == ')' || character == '*' || character == '+') {
                    terminalEscapeState = 5;
                } else if (character == 'P' || character == '^' || character == '_') {
                    terminalEscapeState = 6;
                } else {
                    terminalEscapeState = 0;
                    terminalEscapeSequence.clear();
                    if (character == '7') executeTerminalControl('s');
                    else if (character == '8') executeTerminalControl('u');
                    else if (character == 'D' || character == 'E' || character == 'M') {
                        enterTerminalScreen();
                        terminalScreenMode = true;
                        if (character == 'M') {
                            if (terminalCursorRow == terminalScrollTop) scrollTerminalScreen(-1);
                            else if (terminalCursorRow > 0) --terminalCursorRow;
                        } else {
                            if (character == 'E') writeTerminalCharacter('\r');
                            writeTerminalCharacter('\n');
                        }
                    }
                }
                continue;
            }
            if (terminalEscapeState == 2) {
                if (character >= 0x40 && character <= 0x7e) {
                    executeTerminalControl(char(character));
                    terminalEscapeSequence.clear();
                    terminalEscapeState = 0;
                } else if (character >= 0x20 && character <= 0x3f) {
                    terminalEscapeSequence.push_back(char(character));
                }
                continue;
            }
            if (terminalEscapeState == 3) {
                if (character == '\a' || character == '\x1b') {
                    if (terminalEscapeSequence == "10;?" || terminalEscapeSequence == "11;?") {
                        terminalPendingInput += terminalEscapeSequence == "10;?"
                            ? "\033]10;rgb:afaf/baba/c4c4\033\\"
                            : "\033]11;rgb:1212/1414/1919\033\\";
                    }
                    terminalEscapeSequence.clear();
                    terminalEscapeState = character == '\a' ? 0 : 4;
                } else if (terminalEscapeSequence.size() < 4096) terminalEscapeSequence.push_back(char(character));
                continue;
            }
            if (terminalEscapeState == 4) {
                terminalEscapeState = character == '\\' ? 0 : 3;
                continue;
            }
            if (terminalEscapeState == 5) {
                terminalEscapeState = 0;
                continue;
            }
            if (terminalEscapeState == 6 || terminalEscapeState == 7) {
                terminalEscapeState = terminalEscapeState == 7 && character == '\\' ? 0
                    : (character == '\x1b' ? 7 : 6);
                continue;
            }
            if (character == '\x1b') {
                terminalEscapeState = 1;
            } else writeTerminalCharacter(character);
        }
    }
    flushTerminalInput();
    if (terminalOutput.size() > 100) {
        size_t excess = terminalOutput.size() - 100;
        terminalOutput.erase(terminalOutput.begin(), terminalOutput.begin() + (terminalOutput.size() - 100));
        if (terminalOutputColors.size() >= excess)
            terminalOutputColors.erase(terminalOutputColors.begin(), terminalOutputColors.begin() + excess);
    }
    if (changed) {
        terminalScroll = 0;
        partialRedrawPanel = extraTerminalSessionActive ? PanelRedraw::ExtraTerminal : PanelRedraw::Terminal;
        dirty = true;
    }
}

void Editor::stopTerminalShell() {
    resetTerminalMouse();
    if (terminalMasterFd >= 0) {
        close(terminalMasterFd);
        terminalMasterFd = -1;
    }
    if (terminalShellPid > 0) {
        kill(pid_t(terminalShellPid), SIGHUP);
        int status = 0;
        while (waitpid(pid_t(terminalShellPid), &status, 0) < 0 && errno == EINTR) {}
        terminalShellPid = -1;
    }
}
