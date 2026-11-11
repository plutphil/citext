#include "editor.h"

#include <utility>

void Editor::withExtraTerminalSession(const std::function<void()>& action) {
    auto swapState = [&] {
        std::swap(terminalOutput, extraTerminalSession.output);
        std::swap(terminalOutputColors, extraTerminalSession.outputColors);
        std::swap(terminalInput, extraTerminalSession.input);
        std::swap(terminalFontSize, extraTerminalSession.fontSize);
        std::swap(terminalScroll, extraTerminalSession.scroll);
        std::swap(terminalSelectionActive, extraTerminalSession.selectionActive);
        std::swap(draggingTerminalSelection, extraTerminalSession.draggingSelection);
        std::swap(terminalSelectionAnchorLine, extraTerminalSession.selectionAnchorLine);
        std::swap(terminalSelectionAnchorColumn, extraTerminalSession.selectionAnchorColumn);
        std::swap(terminalSelectionEndLine, extraTerminalSession.selectionEndLine);
        std::swap(terminalSelectionEndColumn, extraTerminalSession.selectionEndColumn);
        std::swap(terminalScrollbarGrabOffset, extraTerminalSession.scrollbarGrabOffset);
#ifndef _WIN32
        std::swap(terminalCurrentLine, extraTerminalSession.currentLine);
        std::swap(terminalCurrentColors, extraTerminalSession.currentColors);
        std::swap(terminalScreen, extraTerminalSession.screen);
        std::swap(terminalGlyphs, extraTerminalSession.glyphs);
        std::swap(terminalUtf8Codepoint, extraTerminalSession.utf8Codepoint);
        std::swap(terminalUtf8Minimum, extraTerminalSession.utf8Minimum);
        std::swap(terminalUtf8Remaining, extraTerminalSession.utf8Remaining);
        std::swap(terminalScreenColors, extraTerminalSession.screenColors);
        std::swap(terminalPendingInput, extraTerminalSession.pendingInput);
        std::swap(terminalEscapeSequence, extraTerminalSession.escapeSequence);
        std::swap(terminalEscapeState, extraTerminalSession.escapeState);
        std::swap(terminalForeground, extraTerminalSession.foreground);
        std::swap(terminalCursorRow, extraTerminalSession.cursorRow);
        std::swap(terminalCursorColumn, extraTerminalSession.cursorColumn);
        std::swap(terminalSavedCursorRow, extraTerminalSession.savedCursorRow);
        std::swap(terminalSavedCursorColumn, extraTerminalSession.savedCursorColumn);
        std::swap(terminalScrollTop, extraTerminalSession.scrollTop);
        std::swap(terminalScrollBottom, extraTerminalSession.scrollBottom);
        std::swap(terminalScreenColumns, extraTerminalSession.screenColumns);
        std::swap(terminalScreenRows, extraTerminalSession.screenRows);
        std::swap(terminalScreenMode, extraTerminalSession.screenMode);
        std::swap(terminalAlternateScreen, extraTerminalSession.alternateScreen);
        std::swap(terminalCursorVisible, extraTerminalSession.cursorVisible);
        std::swap(terminalCarriageReturn, extraTerminalSession.carriageReturn);
        std::swap(terminalWrapPending, extraTerminalSession.wrapPending);
        std::swap(terminalAutoWrap, extraTerminalSession.autoWrap);
        std::swap(terminalMouseMode, extraTerminalSession.mouseMode);
        std::swap(terminalMouseButton, extraTerminalSession.mouseButton);
        std::swap(terminalMouseColumn, extraTerminalSession.mouseColumn);
        std::swap(terminalMouseRow, extraTerminalSession.mouseRow);
        std::swap(terminalMouseSgr, extraTerminalSession.mouseSgr);
        std::swap(terminalMasterFd, extraTerminalSession.masterFd);
        std::swap(terminalShellPid, extraTerminalSession.shellPid);
#endif
    };

    const bool previousFocus = terminalFocused;
    const bool previousSession = extraTerminalSessionActive;
    swapState();
    terminalFocused = true;
    extraTerminalSessionActive = true;
    try {
        action();
    } catch (...) {
        extraTerminalSessionActive = previousSession;
        terminalFocused = previousFocus;
        swapState();
        throw;
    }
    extraTerminalSessionActive = previousSession;
    terminalFocused = previousFocus;
    swapState();
}