#include "editor.h"

#include <algorithm>
#include <cctype>
#include <unordered_set>

std::vector<int> Editor::syntaxColors(const std::string& line, bool& blockComment) const {
    std::vector<int> colors(line.size(), 0);
    size_t first = line.find_first_not_of(" \t");
    if (first != std::string::npos && line[first] == '#') {
        std::fill(colors.begin(), colors.end(), 6);
        return colors;
    }
    static const std::unordered_set<std::string> keywords = {
        "alignas", "auto", "bool", "break", "case", "catch", "char", "class", "const", "constexpr",
        "continue", "default", "delete", "do", "double", "else", "enum", "explicit", "extern", "false",
        "float", "for", "friend", "if", "inline", "int", "long", "namespace", "new", "noexcept",
        "nullptr", "operator", "private", "protected", "public", "return", "short", "signed", "sizeof",
        "static", "struct", "switch", "template", "this", "throw", "true", "try", "typedef", "typename",
        "union", "unsigned", "using", "virtual", "void", "volatile", "while"
    };
    static const std::unordered_set<std::string> types = {
        "size_t", "string", "vector", "unique_ptr", "shared_ptr", "std", "FILE", "GLuint", "Window",
        "Display", "Editor", "Glyph", "XEvent", "XKeyEvent"
    };
    for (size_t i = 0; i < line.size();) {
        if (blockComment) {
            size_t end = line.find("*/", i);
            size_t stop = end == std::string::npos ? line.size() : end + 2;
            std::fill(colors.begin() + i, colors.begin() + stop, 5);
            i = stop;
            if (end != std::string::npos) blockComment = false;
        } else if (i + 1 < line.size() && line[i] == '/' && line[i + 1] == '/') {
            std::fill(colors.begin() + i, colors.end(), 5);
            break;
        } else if (i + 1 < line.size() && line[i] == '/' && line[i + 1] == '*') {
            blockComment = true;
            colors[i++] = 5;
            colors[i++] = 5;
        } else if (line[i] == '"' || line[i] == '\'') {
            char quote = line[i];
            colors[i++] = 3;
            while (i < line.size()) {
                colors[i] = 3;
                if (line[i] == '\\' && i + 1 < line.size()) {
                    colors[++i] = 3;
                } else if (line[i] == quote) {
                    ++i;
                    break;
                }
                ++i;
            }
        } else if (std::isalpha(static_cast<unsigned char>(line[i])) || line[i] == '_') {
            size_t begin = i++;
            while (i < line.size() && (std::isalnum(static_cast<unsigned char>(line[i])) || line[i] == '_')) ++i;
            std::string word = line.substr(begin, i - begin);
            int color = keywords.count(word) ? 1 : (types.count(word) ? 2 : 0);
            std::fill(colors.begin() + begin, colors.begin() + i, color);
        } else if (std::isdigit(static_cast<unsigned char>(line[i]))) {
            size_t begin = i++;
            while (i < line.size() && (std::isalnum(static_cast<unsigned char>(line[i])) || line[i] == '.' || line[i] == '_')) ++i;
            std::fill(colors.begin() + begin, colors.begin() + i, 4);
        } else {
            ++i;
        }
    }
    return colors;
}

