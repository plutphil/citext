#include "editor.h"

#include <X11/keysym.h>

EditorKey editorKeyFromNative(unsigned long nativeKey) {
    KeySym key = static_cast<KeySym>(nativeKey);
    switch (key) {
        case XK_BackSpace: return EditorKey::Backspace;
        case XK_Tab: return EditorKey::Tab;
        case XK_Return:
        case XK_KP_Enter: return EditorKey::Enter;
        case XK_Escape: return EditorKey::Escape;
        case XK_space: return EditorKey::Space;
        case XK_Home: return EditorKey::Home;
        case XK_Left: return EditorKey::Left;
        case XK_Up: return EditorKey::Up;
        case XK_Right: return EditorKey::Right;
        case XK_Down: return EditorKey::Down;
        case XK_End: return EditorKey::End;
        case XK_Delete: return EditorKey::Delete;
        case XK_KP_Add: return EditorKey::Add;
        case XK_KP_Subtract: return EditorKey::Subtract;
        case XK_KP_0: return EditorKey::Numpad0;
        case XK_F3: return EditorKey::F3;
        default:
            if (key >= XK_a && key <= XK_z) key -= XK_a - 'A';
            return key >= 0x20 && key <= 0x7e ? static_cast<EditorKey>(key) : EditorKey::Unknown;
    }
}