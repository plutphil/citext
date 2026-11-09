#include "editor.h"

namespace {

LRESULT CALLBACK editorWindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_SETCURSOR && LOWORD(lParam) == HTCLIENT) {
        HCURSOR cursor = reinterpret_cast<HCURSOR>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (cursor) {
            SetCursor(cursor);
            return TRUE;
        }
    }
    if (message == WM_CLOSE || message == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

}  // namespace

void Editor::updateWindowTitle() {
    if (!window) return;
    int wideCount = MultiByteToWideChar(CP_UTF8, 0, title.c_str(), -1, nullptr, 0);
    if (wideCount <= 0) return;
    std::wstring wideTitle(size_t(wideCount), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, title.c_str(), -1, wideTitle.data(), wideCount);
    SetWindowTextW(window, wideTitle.c_str());
}

bool Editor::initializeNativeWindow() {
    static constexpr wchar_t className[] = L"LazyGlEditorWindow";
    static bool classRegistered = false;
    if (!classRegistered) {
        WNDCLASSW windowClass{};
        windowClass.style = CS_OWNDC;
        windowClass.lpfnWndProc = editorWindowProc;
        windowClass.hInstance = GetModuleHandleW(nullptr);
        windowClass.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        windowClass.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        windowClass.lpszClassName = className;
        if (!RegisterClassW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
        classRegistered = true;
    }
    DWORD style = fullscreen ? WS_POPUP : WS_OVERLAPPEDWINDOW;
    RECT bounds{0, 0, width, height};
    if (fullscreen) {
        width = GetSystemMetrics(SM_CXSCREEN);
        height = GetSystemMetrics(SM_CYSCREEN);
        bounds.right = width;
        bounds.bottom = height;
    } else {
        AdjustWindowRect(&bounds, style, FALSE);
    }
    window = CreateWindowExW(0, className, L"Lazy Text Editor", style,
                             fullscreen ? 0 : CW_USEDEFAULT, fullscreen ? 0 : CW_USEDEFAULT,
                             bounds.right - bounds.left, bounds.bottom - bounds.top,
                             nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!window) return false;
    activeNativeCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(activeNativeCursor));
    deviceContext = GetDC(window);
    if (!deviceContext) return false;
#if EDITOR_ENABLE_OPENGL
    PIXELFORMATDESCRIPTOR pixelFormat{};
    pixelFormat.nSize = sizeof(pixelFormat);
    pixelFormat.nVersion = 1;
    pixelFormat.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_SUPPORT_GDI | PFD_DOUBLEBUFFER;
    pixelFormat.iPixelType = PFD_TYPE_RGBA;
    pixelFormat.cColorBits = 32;
    pixelFormat.cDepthBits = 16;
    pixelFormat.iLayerType = PFD_MAIN_PLANE;
    int format = ChoosePixelFormat(deviceContext, &pixelFormat);
    if (!format || !SetPixelFormat(deviceContext, format, &pixelFormat)) return false;
#endif
    ShowWindow(window, SW_SHOW);
    UpdateWindow(window);
    std::printf("Win32 window shown: %.3f ms from process start; %s renderer not initialized yet\n",
                elapsed(start), x11Only ? "software" : "GL");
    return true;
}