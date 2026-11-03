#include "editor.h"

bool editorKeyEventFromNativeMessage(UINT message, WPARAM wParam, bool control, bool shift, bool alt,
                                     EditorKeyEvent& event) {
    if (message != WM_KEYDOWN && message != WM_SYSKEYDOWN) return false;

    unsigned int key = unsigned(wParam);
    if (key >= 'a' && key <= 'z') key -= 'a' - 'A';
    event = {};
    event.key = editorKeyFromNative(key);
    event.control = control;
    event.shift = shift;
    event.alt = alt;

    if (message == WM_SYSKEYDOWN) {
        bool zoomKey = event.key == static_cast<EditorKey>('=') || event.key == EditorKey::Add ||
                       event.key == static_cast<EditorKey>('-') || event.key == EditorKey::Subtract ||
                       event.key == static_cast<EditorKey>('0') || event.key == EditorKey::Numpad0;
        return control && alt && zoomKey;
    }

    bool specialKey = event.key == EditorKey::Backspace || event.key == EditorKey::Tab ||
                      event.key == EditorKey::Enter || event.key == EditorKey::Escape ||
                      event.key == EditorKey::Home || event.key == EditorKey::Left ||
                      event.key == EditorKey::Up || event.key == EditorKey::Right ||
                      event.key == EditorKey::Down || event.key == EditorKey::End ||
                      event.key == EditorKey::Delete;
    return event.key != EditorKey::Unknown && (control || alt || specialKey);
}

bool editorTextEventFromNativeMessage(UINT message, WPARAM wParam, bool control, bool shift, bool alt,
                                      EditorKeyEvent& event) {
    if (message != WM_CHAR && message != WM_SYSCHAR) return false;
    if (wParam < 32 || wParam >= 127 || (control && !alt)) return false;
    if (message == WM_SYSCHAR && !(control && alt)) return false;

    event = {};
    event.text.push_back(char(wParam));
    event.shift = shift;
    return true;
}

EditorKey editorKeyFromNative(unsigned long nativeKey) {
    unsigned int key = unsigned(nativeKey);
    if (key >= 'a' && key <= 'z') key -= 'a' - 'A';
    switch (key) {
        case VK_BACK: return EditorKey::Backspace;
        case VK_TAB: return EditorKey::Tab;
        case VK_RETURN: return EditorKey::Enter;
        case VK_ESCAPE: return EditorKey::Escape;
        case VK_SPACE: return EditorKey::Space;
        case VK_HOME: return EditorKey::Home;
        case VK_LEFT: return EditorKey::Left;
        case VK_UP: return EditorKey::Up;
        case VK_RIGHT: return EditorKey::Right;
        case VK_DOWN: return EditorKey::Down;
        case VK_END: return EditorKey::End;
        case VK_DELETE: return EditorKey::Delete;
        case VK_ADD: return EditorKey::Add;
        case VK_SUBTRACT: return EditorKey::Subtract;
        case VK_NUMPAD0: return EditorKey::Numpad0;
        case VK_OEM_PLUS: return static_cast<EditorKey>('=');
        case VK_OEM_MINUS: return static_cast<EditorKey>('-');
        default:
            if ((key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9'))
                return static_cast<EditorKey>(key);
            return EditorKey::Unknown;
    }
}