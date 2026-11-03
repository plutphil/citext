#pragma once

#include <string>

enum class EditorKey : unsigned int {
    Unknown = 0,
    Backspace = 8,
    Tab = 9,
    Enter = 13,
    Escape = 27,
    Space = 32,
    Home = 0x24,
    Left = 0x25,
    Up = 0x26,
    Right = 0x27,
    Down = 0x28,
    End = 0x23,
    Delete = 0x2e,
    Add = 0x6b,
    Subtract = 0x6d,
    Numpad0 = 0x60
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
};