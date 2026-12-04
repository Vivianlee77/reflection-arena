#include "platform.hpp"

#include <GL/gl.h>

#include <cstdint>

namespace arena {
namespace {

constexpr wchar_t windowClassName[] = L"ReflectionArenaWindow";
constexpr int wglContextMajorVersion = 0x2091;
constexpr int wglContextMinorVersion = 0x2092;
constexpr int wglContextProfileMask = 0x9126;
constexpr int wglContextCoreProfileBit = 0x00000001;

using CreateContextAttribs = HGLRC(WINAPI*)(HDC, HGLRC, const int*);
using SwapInterval = BOOL(WINAPI*)(int);

} // namespace

Platform::~Platform() {
    close();
}

bool Platform::open(const wchar_t* title, int width, int height, bool hidden) {
    close();
    error_.clear();
    if (width <= 0 || height <= 0) {
        return fail("The requested window size is invalid.");
    }

    module_ = GetModuleHandleW(nullptr);
    WNDCLASSEXW description{};
    description.cbSize = sizeof(description);
    description.style = CS_OWNDC;
    description.lpfnWndProc = &Platform::windowProc;
    description.hInstance = module_;
    description.hCursor = LoadCursor(nullptr, IDC_ARROW);
    description.lpszClassName = windowClassName;
    windowClass_ = RegisterClassExW(&description);
    if (windowClass_ == 0) {
        return fail("Could not register the window class.", GetLastError());
    }

    const DWORD style = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
    RECT windowSize{0, 0, width, height};
    if (!AdjustWindowRect(&windowSize, style, FALSE)) {
        return fail("Could not calculate the window size.", GetLastError());
    }
    window_ = CreateWindowExW(0, windowClassName, title, style,
                              CW_USEDEFAULT, CW_USEDEFAULT,
                              windowSize.right - windowSize.left,
                              windowSize.bottom - windowSize.top,
                              nullptr, nullptr, module_, this);
    if (!window_) {
        return fail("Could not create the window.", GetLastError());
    }
    device_ = GetDC(window_);
    if (!device_) {
        return fail("Could not get the window device context.", GetLastError());
    }

    PIXELFORMATDESCRIPTOR requested{};
    requested.nSize = sizeof(requested);
    requested.nVersion = 1;
    requested.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    requested.iPixelType = PFD_TYPE_RGBA;
    requested.cColorBits = 32;
    requested.cAlphaBits = 8;
    requested.cDepthBits = 24;
    requested.iLayerType = PFD_MAIN_PLANE;
    const int format = ChoosePixelFormat(device_, &requested);
    PIXELFORMATDESCRIPTOR actual{};
    if (!format || !DescribePixelFormat(device_, format, sizeof(actual), &actual)) {
        return fail("Could not choose an OpenGL pixel format.", GetLastError());
    }
    if ((actual.dwFlags & requested.dwFlags) != requested.dwFlags ||
        actual.iPixelType != PFD_TYPE_RGBA || actual.cDepthBits == 0) {
        return fail("The display does not provide an RGBA OpenGL format with depth and double buffering.");
    }
    if (!SetPixelFormat(device_, format, &actual)) {
        return fail("Could not set the OpenGL pixel format.", GetLastError());
    }

    // The Windows OpenGL exports cannot create a core context on their own.
    const HGLRC bootstrap = wglCreateContext(device_);
    if (!bootstrap) {
        return fail("Could not create a bootstrap OpenGL context.", GetLastError());
    }
    if (!wglMakeCurrent(device_, bootstrap)) {
        const DWORD code = GetLastError();
        wglDeleteContext(bootstrap);
        return fail("Could not activate the bootstrap OpenGL context.", code);
    }
    const auto createContext = reinterpret_cast<CreateContextAttribs>(glProc("wglCreateContextAttribsARB"));
    const int attributes[] = {
        wglContextMajorVersion, 3,
        wglContextMinorVersion, 3,
        wglContextProfileMask, wglContextCoreProfileBit,
        0
    };
    if (createContext) {
        context_ = createContext(device_, nullptr, attributes);
    }
    const DWORD contextError = context_ == nullptr && createContext ? GetLastError() : 0;
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(bootstrap);
    if (!context_) {
        return fail("Could not create an OpenGL 3.3 core context. Check the display driver.", contextError);
    }
    if (!wglMakeCurrent(device_, context_)) {
        return fail("Could not activate the OpenGL 3.3 core context.", GetLastError());
    }

    RECT client{};
    GetClientRect(window_, &client);
    width_ = client.right - client.left;
    height_ = client.bottom - client.top;
    running_ = true;
    if (!hidden) {
        const auto swapInterval = reinterpret_cast<SwapInterval>(glProc("wglSwapIntervalEXT"));
        if (swapInterval) {
            swapInterval(1);
        }
        ShowWindow(window_, SW_SHOW);
        UpdateWindow(window_);
    }
    return true;
}

bool Platform::poll() {
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        if (message.message == WM_QUIT) {
            running_ = false;
            break;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return running_;
}

bool Platform::down(int virtualKey) const {
    return virtualKey >= 0 && virtualKey < static_cast<int>(held_.size()) && held_[virtualKey];
}

bool Platform::takePressed(int virtualKey) {
    if (virtualKey < 0 || virtualKey >= static_cast<int>(pressed_.size())) {
        return false;
    }
    const bool pressed = pressed_[virtualKey];
    pressed_[virtualKey] = false;
    return pressed;
}

int Platform::width() const {
    return width_;
}

int Platform::height() const {
    return height_;
}

void Platform::present() {
    if (device_ && width_ > 0 && height_ > 0) {
        SwapBuffers(device_);
    }
}

void* Platform::glProc(const char* name) const {
    const auto address = reinterpret_cast<std::intptr_t>(wglGetProcAddress(name));
    if (address != 0 && address != 1 && address != 2 && address != 3 && address != -1) {
        return reinterpret_cast<void*>(address);
    }
    const HMODULE openGl = GetModuleHandleW(L"opengl32.dll");
    return openGl ? reinterpret_cast<void*>(GetProcAddress(openGl, name)) : nullptr;
}

const std::string& Platform::error() const {
    return error_;
}

LRESULT CALLBACK Platform::windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    auto* platform = reinterpret_cast<Platform*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!platform) {
        return DefWindowProcW(window, message, wParam, lParam);
    }

    switch (message) {
    case WM_CLOSE:
    case WM_DESTROY:
        platform->running_ = false;
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE:
        platform->width_ = wParam == SIZE_MINIMIZED ? 0 : LOWORD(lParam);
        platform->height_ = wParam == SIZE_MINIMIZED ? 0 : HIWORD(lParam);
        return 0;
    case WM_KILLFOCUS:
        platform->held_.fill(false);
        platform->pressed_.fill(false);
        return 0;
    case WM_KEYDOWN:
    case WM_KEYUP:
        if (wParam < platform->held_.size()) {
            const bool pressed = message == WM_KEYDOWN;
            const bool repeat = (lParam & (LPARAM{1} << 30)) != 0;
            if (pressed && !repeat && !platform->held_[wParam]) {
                platform->pressed_[wParam] = true;
            }
            platform->held_[wParam] = pressed;
        }
        return 0;
    default:
        return DefWindowProcW(window, message, wParam, lParam);
    }
}

void Platform::close() {
    running_ = false;
    held_.fill(false);
    pressed_.fill(false);
    if (context_) {
        if (wglGetCurrentContext() == context_) {
            wglMakeCurrent(nullptr, nullptr);
        }
        wglDeleteContext(context_);
        context_ = nullptr;
    }
    if (device_) {
        ReleaseDC(window_, device_);
        device_ = nullptr;
    }
    if (window_) {
        DestroyWindow(window_);
        window_ = nullptr;
    }
    if (windowClass_) {
        UnregisterClassW(windowClassName, module_);
        windowClass_ = 0;
    }
    width_ = 0;
    height_ = 0;
}

bool Platform::fail(const char* reason, DWORD windowsError) {
    error_ = reason;
    if (windowsError != 0) {
        error_ += " Windows error " + std::to_string(windowsError) + ".";
    }
    close();
    return false;
}

} // namespace arena
