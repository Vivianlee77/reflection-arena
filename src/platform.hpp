#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <array>
#include <string>

namespace arena {

class Platform {
public:
    Platform() = default;
    ~Platform();
    Platform(const Platform&) = delete;
    Platform& operator=(const Platform&) = delete;

    bool open(const wchar_t* title, int width, int height, bool hidden = false);
    bool poll();
    bool down(int virtualKey) const;
    bool takePressed(int virtualKey);
    int width() const;
    int height() const;
    void present();
    void* glProc(const char* name) const;
    const std::string& error() const;

private:
    static LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    void close();
    bool fail(const char* reason, DWORD windowsError = 0);

    HINSTANCE module_{};
    ATOM windowClass_{};
    HWND window_{};
    HDC device_{};
    HGLRC context_{};
    int width_{};
    int height_{};
    bool running_{};
    std::array<bool, 256> held_{};
    std::array<bool, 256> pressed_{};
    std::string error_;
};

} // namespace arena
