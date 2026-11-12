#include "editor.h"
#include <algorithm>
#include <string>
#include <utility>

void Editor::copyTerminalSelection() {
    if (!terminalSelectionActive) return;
    size_t startLine = terminalSelectionAnchorLine;
    size_t startColumn = terminalSelectionAnchorColumn;
    size_t endLine = terminalSelectionEndLine;
    size_t endColumn = terminalSelectionEndColumn;
    if (startLine > endLine || (startLine == endLine && startColumn > endColumn)) {
        std::swap(startLine, endLine);
        std::swap(startColumn, endColumn);
    }
    clipboardText.clear();
    size_t lineCount = terminalOutput.size();
#ifndef _WIN32
    if (terminalFocused || !terminalCurrentLine.empty()) ++lineCount;
#endif
    if (lineCount == 0) return;
    endLine = std::min(endLine, lineCount - 1);
    for (size_t row = startLine; row <= endLine; ++row) {
#ifdef _WIN32
        const std::string& line = terminalOutput[row];
#else
        const std::string& line = row < terminalOutput.size() ? terminalOutput[row] : terminalCurrentLine;
#endif
        size_t first = row == startLine ? std::min(startColumn, line.size()) : 0;
        size_t last = row == endLine ? std::min(endColumn, line.size()) : line.size();
        if (last < first) std::swap(first, last);
        clipboardText.append(line, first, last - first);
        if (row < endLine) clipboardText.push_back('\n');
    }
    publishClipboardText();
}

void Editor::updateTerminalSelection(int x, int y) {
    partialRedrawPanel = extraTerminalSessionActive ? PanelRedraw::ExtraTerminal : PanelRedraw::Terminal;
    int outputTop = terminalOutputTop();
    int panelBottom = terminalOutputBottom();
    const Glyph* glyphs = terminalGlyphCache(activeTerminalFontSize());
    int rowHeight = std::max(1, terminalFontLineHeight(activeTerminalFontSize()) + scaleUi(3));
    int visible = std::max(0, (panelBottom - outputTop) / rowHeight);
    size_t lineCount = terminalLineCount();
    if (lineCount == 0 || visible == 0) return;
    size_t end = lineCount - std::min(terminalScroll, lineCount);
    size_t first = end > size_t(visible) ? end - size_t(visible) : 0;
    int row = std::clamp((y - outputTop) / rowHeight, 0, visible - 1);
    size_t lineIndex = std::min(first + size_t(row), lineCount - 1);
#ifdef _WIN32
    const std::string& line = terminalOutput[lineIndex];
#else
    const std::string& line = lineIndex < terminalOutput.size() ? terminalOutput[lineIndex] : terminalCurrentLine;
#endif
    int terminalLeft = extraTerminalSessionActive ? editorContentRight() : editorContentLeft();
    int cursorX = x - (terminalLeft + scaleUi(12));
    size_t column = 0;
    int advance = 0;
    while (column < line.size()) {
        unsigned char character = static_cast<unsigned char>(line[column]);
        int glyphAdvance = character >= 32 ? glyphs[std::min<int>(character, 127)].advance : 0;
        if (cursorX < advance + glyphAdvance / 2) break;
        advance += glyphAdvance;
        ++column;
    }
    if (draggingTerminalSelection) {
        terminalSelectionEndLine = lineIndex;
        terminalSelectionEndColumn = column;
        terminalSelectionActive = terminalSelectionAnchorLine != terminalSelectionEndLine ||
                                  terminalSelectionAnchorColumn != terminalSelectionEndColumn;
    }
    dirty = true;
}
