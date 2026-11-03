#include "editor.h"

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