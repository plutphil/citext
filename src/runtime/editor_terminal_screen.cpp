#include "editor.h"
#include <algorithm>
#include <codecvt>
#include <cstdlib>
#include <locale>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#ifndef _WIN32
void Editor::enterTerminalScreen() {
    const size_t rows = size_t(std::clamp(terminalVisibleRows(), 1, 200));
    const size_t columns = size_t(terminalColumns());
    const bool importOutput = terminalScreen.empty() && !terminalAlternateScreen;
    if (rows == size_t(terminalScreenRows) && columns == size_t(terminalScreenColumns) &&
        terminalScreen.size() == rows && !terminalScreen.empty() && terminalScreen.front().size() == columns) return;
    terminalScreenRows = int(rows);
    terminalScreenColumns = int(columns);
    terminalScreen.resize(rows);
    terminalScreenColors.resize(rows);
    for (size_t row = 0; row < rows; ++row) {
        terminalScreen[row].resize(columns, ' ');
        terminalScreenColors[row].resize(columns, 256);
    }
    terminalCursorRow = std::min(terminalCursorRow, rows - 1);
    terminalCursorColumn = std::min(terminalCursorColumn, columns - 1);
    terminalScrollTop = 0;
    terminalScrollBottom = rows - 1;
    terminalWrapPending = false;
    if (importOutput) {
        std::codecvt_utf8<char32_t> converter;
        const size_t count = terminalOutput.size() + 1;
        const size_t first = count > rows ? count - rows : 0;
        for (size_t index = first; index < count; ++index) {
            const auto& text = index == terminalOutput.size() ? terminalCurrentLine : terminalOutput[index];
            const auto* colors = index == terminalOutput.size() ? &terminalCurrentColors
                : (index < terminalOutputColors.size() ? &terminalOutputColors[index] : nullptr);
            std::u32string decoded(text.size(), U' ');
            std::mbstate_t conversionState{};
            const char* nextByte = text.data();
            char32_t* nextCodepoint = decoded.data();
            const auto result = converter.in(conversionState, text.data(), text.data() + text.size(), nextByte,
                decoded.data(), decoded.data() + decoded.size(), nextCodepoint);
            decoded.resize(size_t(nextCodepoint - decoded.data()));
            if (result == std::codecvt_base::error || result == std::codecvt_base::partial)
                decoded.push_back(U'\ufffd');
            size_t byteOffset = 0;
            for (size_t column = 0; column < std::min(columns, decoded.size()); ++column) {
                terminalScreen[index - first][column] = decoded[column];
                if (colors && byteOffset < colors->size())
                    terminalScreenColors[index - first][column] = (*colors)[byteOffset];
                const char32_t codepoint = decoded[column];
                byteOffset += codepoint < 0x80 ? 1 : (codepoint < 0x800 ? 2 : (codepoint < 0x10000 ? 3 : 4));
            }
            if (index == terminalOutput.size()) terminalCursorColumn = std::min(columns - 1, decoded.size());
        }
        terminalCursorRow = count - first - 1;
    }
}

void Editor::scrollTerminalScreen(int lines) {
    if (terminalScreen.empty() || lines == 0) return;
    const size_t top = std::min(terminalScrollTop, terminalScreen.size() - 1);
    const size_t bottom = std::min(terminalScrollBottom, terminalScreen.size() - 1);
    if (top > bottom) return;
    const size_t count = std::min<size_t>(size_t(std::abs(lines)), bottom - top + 1);
    if (lines > 0) {
        for (size_t row = top; row + count <= bottom; ++row) {
            terminalScreen[row] = std::move(terminalScreen[row + count]);
            terminalScreenColors[row] = std::move(terminalScreenColors[row + count]);
        }
        for (size_t row = bottom + 1 - count; row <= bottom; ++row) {
            terminalScreen[row].assign(size_t(terminalScreenColumns), ' ');
            terminalScreenColors[row].assign(size_t(terminalScreenColumns), 256);
        }
    } else {
        for (size_t row = bottom + 1 - count; row > top; --row) {
            terminalScreen[row + count - 1] = std::move(terminalScreen[row - 1]);
            terminalScreenColors[row + count - 1] = std::move(terminalScreenColors[row - 1]);
        }
        for (size_t row = top; row < top + count; ++row) {
            terminalScreen[row].assign(size_t(terminalScreenColumns), ' ');
            terminalScreenColors[row].assign(size_t(terminalScreenColumns), 256);
        }
    }
}

void Editor::writeTerminalCharacter(unsigned char character) {
    if (!terminalScreenMode || character < 128) {
        terminalUtf8Remaining = 0;
        writeTerminalCodepoint(character);
        return;
    }
    if (terminalUtf8Remaining && (character & 0xc0) == 0x80) {
        terminalUtf8Codepoint = (terminalUtf8Codepoint << 6) | (character & 0x3f);
        if (--terminalUtf8Remaining == 0)
            writeTerminalCodepoint(terminalUtf8Codepoint >= terminalUtf8Minimum && terminalUtf8Codepoint <= 0x10ffff &&
                !(terminalUtf8Codepoint >= 0xd800 && terminalUtf8Codepoint <= 0xdfff)
                    ? terminalUtf8Codepoint : U'\ufffd');
    } else if (character >= 0xc2 && character <= 0xf4) {
        terminalUtf8Remaining = character < 0xe0 ? 1 : (character < 0xf0 ? 2 : 3);
        terminalUtf8Minimum = terminalUtf8Remaining == 1 ? 0x80 : (terminalUtf8Remaining == 2 ? 0x800 : 0x10000);
        terminalUtf8Codepoint = character & (terminalUtf8Remaining == 1 ? 0x1f :
            (terminalUtf8Remaining == 2 ? 0x0f : 0x07));
    } else {
        terminalUtf8Remaining = 0;
        writeTerminalCodepoint(U'\ufffd');
    }
}

void Editor::writeTerminalCodepoint(char32_t character) {
    if (terminalScreenMode) {
        enterTerminalScreen();
        if (character < 32 || character == 0x7f) terminalWrapPending = false;
        if (character == '\r') terminalCursorColumn = 0;
        else if (character == '\n') {
            if (terminalCursorRow == terminalScrollBottom) scrollTerminalScreen(1);
            else if (terminalCursorRow < size_t(terminalScreenRows - 1)) ++terminalCursorRow;
        } else if (character == '\b' || character == 0x7f) {
            if (terminalCursorColumn > 0) --terminalCursorColumn;
        } else if (character == '\t') {
            terminalCursorColumn = std::min(size_t(terminalScreenColumns - 1),
                (terminalCursorColumn + 8) & ~size_t(7));
        } else if (character >= 32) {
            if (terminalWrapPending) {
                terminalCursorColumn = 0;
                if (terminalCursorRow == terminalScrollBottom) scrollTerminalScreen(1);
                else if (terminalCursorRow < size_t(terminalScreenRows - 1)) ++terminalCursorRow;
                terminalWrapPending = false;
            }
            terminalScreen[terminalCursorRow][terminalCursorColumn] = character;
            terminalScreenColors[terminalCursorRow][terminalCursorColumn] = terminalForeground;
            if (terminalCursorColumn + 1 >= size_t(terminalScreenColumns)) {
                terminalWrapPending = terminalAutoWrap;
            } else ++terminalCursorColumn;
        }
        return;
    }
    if (character == '\r') {
        terminalCarriageReturn = true;
    } else if (character == '\n') {
        terminalCarriageReturn = false;
        terminalOutput.push_back(std::move(terminalCurrentLine));
        terminalCurrentLine.clear();
        terminalOutputColors.push_back(std::move(terminalCurrentColors));
        terminalCurrentColors.clear();
    } else {
        if (terminalCarriageReturn) {
            terminalCurrentLine.clear();
            terminalCurrentColors.clear();
            terminalCarriageReturn = false;
        }
        if (character == '\b' || character == 0x7f) {
            if (!terminalCurrentLine.empty()) {
                terminalCurrentLine.pop_back();
                terminalCurrentColors.pop_back();
            }
        } else if (character == '\t' || character >= 32) {
            terminalCurrentLine.push_back(char(character));
            terminalCurrentColors.push_back(terminalForeground);
        }
    }
}

void Editor::executeTerminalControl(char command) {
    std::string sequence = terminalEscapeSequence;
    bool privateMode = !sequence.empty() && sequence.front() == '?';
    if (privateMode) sequence.erase(sequence.begin());
    std::vector<int> parameters;
    std::stringstream parser(sequence);
    std::string parameter;
    while (std::getline(parser, parameter, ';'))
        parameters.push_back(parameter.empty() ? 0 : std::atoi(parameter.c_str()));
    auto parameterAt = [&](size_t index, int fallback = 1) {
        return index < parameters.size() && parameters[index] != 0 ? parameters[index] : fallback;
    };
    if (command != 'm') terminalWrapPending = false;
    if (command == 'n' && !privateMode) {
        if (parameterAt(0, 0) == 5) terminalPendingInput += "\033[0n";
        if (parameterAt(0, 0) == 6) {
            const size_t row = terminalScreenMode ? terminalCursorRow
                : std::min(terminalOutput.size(), size_t(std::max(1, terminalVisibleRows()) - 1));
            const size_t column = terminalScreenMode ? terminalCursorColumn : terminalCurrentLine.size();
            terminalPendingInput += "\033[" + std::to_string(row + 1) + ";" +
                std::to_string(std::min(column, size_t(terminalColumns() - 1)) + 1) + "R";
        }
        return;
    }
    if (command == 'c') {
        terminalPendingInput += sequence.empty() || sequence == "0" ? "\033[?1;2c" : "";
        return;
    }
    if (command == 't' && parameterAt(0, 0) == 18) {
        terminalPendingInput += "\033[8;" + std::to_string(std::clamp(terminalVisibleRows(), 1, 200)) +
            ";" + std::to_string(terminalColumns()) + "t";
        return;
    }
    if (privateMode && (command == 'h' || command == 'l')) {
        const bool enabled = command == 'h';
        for (int mode : parameters) {
            if (mode == 1049 || mode == 1047) {
                terminalAlternateScreen = enabled;
                terminalScreenMode = enabled;
                if (enabled) {
                    terminalScreen.clear();
                    terminalScreenColors.clear();
                    terminalScroll = 0;
                    terminalCursorRow = terminalCursorColumn = 0;
                    enterTerminalScreen();
                    for (auto& row : terminalScreen) std::fill(row.begin(), row.end(), ' ');
                } else {
                    terminalScreen.clear();
                    terminalScreenColors.clear();
                }
            } else if (mode == 25) terminalCursorVisible = enabled;
            else if (mode == 7) terminalAutoWrap = enabled;
            else if (mode == 9 || mode == 1000 || mode == 1002 || mode == 1003) {
                if (enabled || terminalMouseMode == mode) {
                    terminalMouseMode = enabled ? mode : 0;
                    terminalMouseButton = 0;
                    terminalMouseColumn = terminalMouseRow = -1;
                }
            } else if (mode == 1006) terminalMouseSgr = enabled;
        }
        return;
    }
    if (command == 'm') {
        if (parameters.empty()) terminalForeground = 256;
        for (size_t index = 0; index < parameters.size(); ++index) {
            int code = parameters[index];
            if (code == 0 || code == 39) terminalForeground = 256;
            else if (code >= 30 && code <= 37) terminalForeground = static_cast<unsigned short>(code - 30);
            else if (code >= 90 && code <= 97) terminalForeground = static_cast<unsigned short>(code - 90 + 8);
            else if (code == 38 && index + 2 < parameters.size() && parameters[index + 1] == 5) {
                terminalForeground = static_cast<unsigned short>(std::clamp(parameters[index + 2], 0, 255));
                index += 2;
            } else if (code == 38 && index + 4 < parameters.size() && parameters[index + 1] == 2) {
                const int red = std::clamp(parameters[index + 2], 0, 255);
                const int green = std::clamp(parameters[index + 3], 0, 255);
                const int blue = std::clamp(parameters[index + 4], 0, 255);
                static constexpr int levels[] = {0, 95, 135, 175, 215, 255};
                auto nearestLevel = [&](int value) {
                    int best = 0;
                    for (int level = 1; level < 6; ++level)
                        if (std::abs(levels[level] - value) < std::abs(levels[best] - value)) best = level;
                    return best;
                };
                terminalForeground = static_cast<unsigned short>(16 + 36 * nearestLevel(red) +
                    6 * nearestLevel(green) + nearestLevel(blue));
                index += 4;
            }
        }
        return;
    }
    if (command == 'H' || command == 'f') {
        enterTerminalScreen();
        terminalScreenMode = true;
        terminalCursorRow = size_t(std::clamp(parameterAt(0) - 1, 0, terminalScreenRows - 1));
        terminalCursorColumn = size_t(std::clamp(parameterAt(1) - 1, 0, terminalScreenColumns - 1));
    } else if (command == 'A' || command == 'B' || command == 'C' || command == 'D' ||
               command == 'G' || command == 'd' || command == 'E' || command == 'F') {
        enterTerminalScreen();
        terminalScreenMode = true;
        int amount = parameterAt(0);
        if (command == 'A' || command == 'F') terminalCursorRow = size_t(std::max(0, int(terminalCursorRow) - amount));
        if (command == 'B' || command == 'E') terminalCursorRow = std::min(size_t(terminalScreenRows - 1), terminalCursorRow + size_t(amount));
        if (command == 'C') terminalCursorColumn = std::min(size_t(terminalScreenColumns - 1), terminalCursorColumn + size_t(amount));
        if (command == 'D') terminalCursorColumn = size_t(std::max(0, int(terminalCursorColumn) - amount));
        if (command == 'G') terminalCursorColumn = size_t(std::clamp(amount - 1, 0, terminalScreenColumns - 1));
        if (command == 'd') terminalCursorRow = size_t(std::clamp(amount - 1, 0, terminalScreenRows - 1));
        if (command == 'E' || command == 'F') terminalCursorColumn = 0;
    } else if (command == 'J' || command == 'K') {
        if (command == 'K' && !terminalScreenMode) return;
        enterTerminalScreen();
        terminalScreenMode = true;
        int mode = parameterAt(0, 0);
        size_t rowBegin = command == 'J' && mode == 1 ? 0 : terminalCursorRow;
        size_t rowEnd = command == 'J' && mode == 0 ? size_t(terminalScreenRows - 1) : terminalCursorRow;
        for (size_t row = rowBegin; row <= rowEnd; ++row) {
            size_t begin = command == 'J' ? (row == terminalCursorRow && mode == 0 ? terminalCursorColumn : 0)
                                           : (row == terminalCursorRow && mode == 1 ? 0 : terminalCursorColumn);
            size_t end = command == 'J' ? (row == terminalCursorRow && mode == 1
                                             ? terminalCursorColumn + 1 : size_t(terminalScreenColumns))
                                         : (row == terminalCursorRow && mode == 0 ? size_t(terminalScreenColumns) : terminalCursorColumn + 1);
            if (mode == 2 || mode == 3) { begin = 0; end = size_t(terminalScreenColumns); }
            end = std::min(end, size_t(terminalScreenColumns));
            for (size_t column = begin; column < end; ++column) {
                terminalScreen[row][column] = ' ';
                terminalScreenColors[row][column] = 256;
            }
        }
        if (command == 'J' && (mode == 2 || mode == 3)) {
            for (size_t row = 0; row < terminalScreen.size(); ++row) {
                std::fill(terminalScreen[row].begin(), terminalScreen[row].end(), ' ');
                std::fill(terminalScreenColors[row].begin(), terminalScreenColors[row].end(), 256);
            }
            if (mode == 3) {
                terminalOutput.clear();
                terminalOutputColors.clear();
                terminalScroll = 0;
            }
        }
    } else if (command == 'S' || command == 'T') {
        if (!terminalScreenMode) return;
        scrollTerminalScreen(command == 'S' ? parameterAt(0) : -parameterAt(0));
    } else if (command == '@' || command == 'P' || command == 'X') {
        if (!terminalScreenMode) return;
        enterTerminalScreen();
        size_t count = std::min<size_t>(size_t(parameterAt(0)), size_t(terminalScreenColumns) - terminalCursorColumn);
        auto& row = terminalScreen[terminalCursorRow];
        auto& colors = terminalScreenColors[terminalCursorRow];
        if (command == '@') {
            for (size_t column = size_t(terminalScreenColumns) - count; column-- > terminalCursorColumn;) {
                row[column + count] = row[column];
                colors[column + count] = colors[column];
            }
        } else if (command == 'P') {
            for (size_t column = terminalCursorColumn; column + count < size_t(terminalScreenColumns); ++column) {
                row[column] = row[column + count];
                colors[column] = colors[column + count];
            }
        }
        const size_t clearBegin = command == '@' || command == 'X' ? terminalCursorColumn
            : size_t(terminalScreenColumns) - count;
        for (size_t column = clearBegin; column < clearBegin + count; ++column) {
            row[column] = ' ';
            colors[column] = 256;
        }
    } else if (command == 'L' || command == 'M') {
        if (!terminalScreenMode || terminalCursorRow < terminalScrollTop || terminalCursorRow > terminalScrollBottom) return;
        const size_t count = std::min<size_t>(size_t(parameterAt(0)), terminalScrollBottom - terminalCursorRow + 1);
        const size_t previousTop = terminalScrollTop;
        terminalScrollTop = terminalCursorRow;
        scrollTerminalScreen(command == 'L' ? -int(count) : int(count));
        terminalScrollTop = previousTop;
    } else if (command == 's') {
        terminalSavedCursorRow = terminalCursorRow;
        terminalSavedCursorColumn = terminalCursorColumn;
    } else if (command == 'u') {
        terminalCursorRow = std::min(terminalSavedCursorRow, size_t(std::max(0, terminalScreenRows - 1)));
        terminalCursorColumn = std::min(terminalSavedCursorColumn, size_t(std::max(0, terminalScreenColumns - 1)));
    } else if (command == 'r') {
        enterTerminalScreen();
        terminalScreenMode = true;
        terminalScrollTop = size_t(std::clamp(parameterAt(0) - 1, 0, terminalScreenRows - 1));
        terminalScrollBottom = size_t(std::clamp(parameterAt(1, terminalScreenRows) - 1,
                                                 int(terminalScrollTop), terminalScreenRows - 1));
        terminalCursorRow = terminalScrollTop;
        terminalCursorColumn = 0;
    }
}
#endif
