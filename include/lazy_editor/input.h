#pragma once

#include <string>

enum class EditorKey : unsigned int {
    Unknown = 0,
    Backspace = 8,
    Tab = 9,
    Enter = 13,
    Escape = 27,
    Space = 32,
    Home = 0x100,
    Left,
    Up,
    Right,
    Down,
    End,
    Delete,
    Add,
    Subtract,
    Numpad0,
    F3
};

struct EditorKeyEvent {
    EditorKey key = EditorKey::Unknown;
    bool control = false;
    bool shift = false;
    bool alt = false;
    std::string text;
};

struct EditorPointerEvent {
    int x = 0;
    int y = 0;
    int button = 0;
    bool control = false;
    bool shift = false;
    bool alt = false;
};