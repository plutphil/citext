#include "editor.h"

void Editor::updatePointerCursor(int x, int y) {
    PointerCursor cursor = pointerCursorAt(x, y);
    if (cursor == activePointerCursor) return;
    activePointerCursor = cursor;
    Cursor nativeCursor = arrowCursor;
    switch (cursor) {
        case PointerCursor::Text: nativeCursor = textCursor; break;
        case PointerCursor::Hand: nativeCursor = handCursor; break;
        case PointerCursor::ResizeHorizontal: nativeCursor = resizeHorizontalCursor; break;
        case PointerCursor::ResizeVertical: nativeCursor = resizeVerticalCursor; break;
        case PointerCursor::Arrow: break;
    }
    if (display && window && nativeCursor != None) XDefineCursor(display, window, nativeCursor);
}
