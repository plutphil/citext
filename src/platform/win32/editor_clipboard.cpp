#include "editor.h"
#include <string>

void Editor::publishClipboardText() {
    if (!OpenClipboard(window)) return;
    EmptyClipboard();
    int wideCount = MultiByteToWideChar(CP_UTF8, 0, clipboardText.c_str(), -1, nullptr, 0);
    if (wideCount > 0) {
        HGLOBAL data = GlobalAlloc(GMEM_MOVEABLE, size_t(wideCount) * sizeof(wchar_t));
        if (data) {
            wchar_t* wideText = static_cast<wchar_t*>(GlobalLock(data));
            if (wideText) {
                MultiByteToWideChar(CP_UTF8, 0, clipboardText.c_str(), -1, wideText, wideCount);
                GlobalUnlock(data);
                if (!SetClipboardData(CF_UNICODETEXT, data)) GlobalFree(data);
            } else GlobalFree(data);
        }
    }
    CloseClipboard();
}

void Editor::pasteClipboard() {
    if (!OpenClipboard(window)) return;
    HANDLE data = GetClipboardData(CF_UNICODETEXT);
    if (data) {
        const wchar_t* wideText = static_cast<const wchar_t*>(GlobalLock(data));
        if (wideText) {
            int byteCount = WideCharToMultiByte(CP_UTF8, 0, wideText, -1, nullptr, 0, nullptr, nullptr);
            if (byteCount > 1) {
                std::string text(size_t(byteCount), '\0');
                WideCharToMultiByte(CP_UTF8, 0, wideText, -1, text.data(), byteCount, nullptr, nullptr);
                text.resize(size_t(byteCount - 1));
                if (clipboardPasteToExtraTerminal) {
                    terminalInput += text;
                } else if (clipboardPasteToTerminal) {
                    terminalInput += text;
                } else {
                    insertText(text);
                    ensureCaretVerticallyVisible();
                }
                dirty = true;
            }
            GlobalUnlock(data);
        }
    }
    CloseClipboard();
    clipboardPasteToTerminal = false;
    clipboardPasteToExtraTerminal = false;
}
