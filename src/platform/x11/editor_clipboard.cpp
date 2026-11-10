#include "editor.h"
#include <X11/Xatom.h>
#include <string>

void Editor::publishClipboardText() {
    XSetSelectionOwner(display, clipboardAtom, window, CurrentTime);
    XFlush(display);
}

void Editor::pasteClipboard() {
    awaitingClipboard = true;
    clipboardFallback = false;
    XConvertSelection(display, clipboardAtom, utf8Atom, clipboardProperty, window, CurrentTime);
    XFlush(display);
}

void Editor::handleSelectionEvent(XEvent& event) {
    if (event.type == SelectionRequest) {
        XSelectionRequestEvent& request = event.xselectionrequest;
        XEvent response{};
        response.xselection.type = SelectionNotify;
        response.xselection.display = request.display;
        response.xselection.requestor = request.requestor;
        response.xselection.selection = request.selection;
        response.xselection.target = request.target;
        response.xselection.time = request.time;
        response.xselection.property = None;
        Atom property = request.property == None ? request.target : request.property;
        if (request.selection == clipboardAtom && request.target == targetsAtom) {
            Atom targets[] = {targetsAtom, utf8Atom, XA_STRING};
            XChangeProperty(display, request.requestor, property, XA_ATOM, 32, PropModeReplace,
                            reinterpret_cast<unsigned char*>(targets), 3);
            response.xselection.property = property;
        } else if (request.selection == clipboardAtom &&
                   (request.target == utf8Atom || request.target == XA_STRING)) {
            XChangeProperty(display, request.requestor, property, request.target, 8, PropModeReplace,
                            reinterpret_cast<const unsigned char*>(clipboardText.data()),
                            int(clipboardText.size()));
            response.xselection.property = property;
        }
        XSendEvent(display, request.requestor, False, 0, &response);
        XFlush(display);
    } else if (event.type == SelectionNotify && awaitingClipboard) {
        if (event.xselection.property == None) {
            if (!clipboardFallback) {
                clipboardFallback = true;
                XConvertSelection(display, clipboardAtom, XA_STRING, clipboardProperty, window, CurrentTime);
                XFlush(display);
            } else {
                awaitingClipboard = false;
                clipboardPasteToTerminal = false;
                clipboardPasteToExtraTerminal = false;
            }
            return;
        }
        Atom actualType = None;
        int actualFormat = 0;
        unsigned long itemCount = 0, bytesAfter = 0;
        unsigned char* data = nullptr;
        int status = XGetWindowProperty(display, window, clipboardProperty, 0, 1L << 20, True,
                                        AnyPropertyType, &actualType, &actualFormat,
                                        &itemCount, &bytesAfter, &data);
        if (status == Success && data && actualFormat == 8 && itemCount > 0) {
            std::string text(reinterpret_cast<char*>(data), itemCount);
            if (clipboardPasteToExtraTerminal) writeExtraTerminalInput(text);
            else if (clipboardPasteToTerminal) writeTerminalInput(text);
            else insertText(text);
        }
        if (data) XFree(data);
        awaitingClipboard = false;
        if (!clipboardPasteToTerminal && !clipboardPasteToExtraTerminal) {
            ensureCaretVerticallyVisible();
        }
        clipboardPasteToTerminal = false;
        clipboardPasteToExtraTerminal = false;
        dirty = true;
    }
}
