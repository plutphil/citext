#include "editor.h"

void Editor::updatePointerCursor(int x, int y) {
    PointerCursor cursor = pointerCursorAt(x, y);
    if (cursor == activePointerCursor) return;
    activePointerCursor = cursor;
    LPCWSTR resource = MAKEINTRESOURCEW(32512);
    switch (cursor) {
        case PointerCursor::Text: resource = MAKEINTRESOURCEW(32513); break;
        case PointerCursor::Hand: resource = MAKEINTRESOURCEW(32649); break;
        case PointerCursor::ResizeHorizontal: resource = MAKEINTRESOURCEW(32644); break;
        case PointerCursor::ResizeVertical: resource = MAKEINTRESOURCEW(32645); break;
        case PointerCursor::Arrow: break;
    }
    activeNativeCursor = LoadCursorW(nullptr, resource);
    if (window && activeNativeCursor) {
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(activeNativeCursor));
        SetCursor(activeNativeCursor);
    }
}
