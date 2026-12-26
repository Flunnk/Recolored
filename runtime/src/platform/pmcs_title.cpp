// Keep the SDK's SDL window creation, flags, GamePad and FPS text intact.
#include <SDL3/SDL.h>
#include <string>
#include <string_view>

#if defined(_WIN32) && defined(PMCS_CNFP01)
#include <windows.h>

extern "C" void pmcs_apply_window_icon(SDL_Window* window) {
    if (!window) return;
    auto hwnd = static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(window),
                                                         SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
    if (!hwnd) return;
    HINSTANCE inst = GetModuleHandleW(nullptr);
    HICON big = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                              GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON),
                                              LR_DEFAULTCOLOR | LR_SHARED));
    HICON small = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                                GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON),
                                                LR_DEFAULTCOLOR | LR_SHARED));
    if (big) {
        SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(big));
        SetClassLongPtrW(hwnd, GCLP_HICON, reinterpret_cast<LONG_PTR>(big));
    }
    if (small) {
        SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(small));
        SetClassLongPtrW(hwnd, GCLP_HICONSM, reinterpret_cast<LONG_PTR>(small));
    }
}
#endif

static std::string game_title(const char* title) {
    std::string value = title ? title : "";
    for (std::string_view old : {"The Legend of Zelda: The Wind Waker HD", "Wind Waker HD", "Paper Mario: Color Splash"}) {
        if (value.starts_with(old)) {
            value.replace(0,old.size(),"Paper Mario: Recolored");
            break;
        }
    }
    return value;
}
extern "C" SDL_Window* __real_SDL_CreateWindow(const char*,int,int,SDL_WindowFlags);
extern "C" SDL_Window* __wrap_SDL_CreateWindow(const char* title,int w,int h,SDL_WindowFlags flags) {
    SDL_Window* win = __real_SDL_CreateWindow(game_title(title).c_str(),w,h,flags);
#if defined(_WIN32) && defined(PMCS_CNFP01)
    pmcs_apply_window_icon(win);
#endif
    return win;
}
extern "C" bool __real_SDL_SetWindowTitle(SDL_Window*,const char*);
extern "C" bool __wrap_SDL_SetWindowTitle(SDL_Window* window,const char* title) {
    return __real_SDL_SetWindowTitle(window,game_title(title).c_str());
}

#ifdef PMCS_CNFP01
#include "../pmcs_boot.h"
#include <cstdio>
#include <algorithm>

// During startup the Vulkan swapchain does not exist yet. Paint the same
// native window, in one blit, until Vulkan takes over. Negative clears it.
void pmcs::draw_warmup(SDL_Window* window, int percent) {
    if (!window || (SDL_GetWindowFlags(window) & SDL_WINDOW_HIDDEN)) return;
    auto hwnd = static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(window),
                                                        SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
    RECT area{};
    if (!hwnd || !GetClientRect(hwnd, &area) || !area.right || !area.bottom) return;
    HDC screen = GetDC(hwnd);
    if (!screen) return;
    HDC dc = CreateCompatibleDC(screen);
    HBITMAP buffer = CreateCompatibleBitmap(screen, area.right, area.bottom);
    if (dc && buffer) {
        auto old = SelectObject(dc, buffer);
        FillRect(dc, &area, (HBRUSH)GetStockObject(BLACK_BRUSH));
        if (percent >= 0) {
            int w = std::min(area.right * 2 / 3, 480L);
            int x = (area.right - w) / 2, y = area.bottom / 2;
            auto font = CreateFontW(-std::clamp(w / 20, 12, 24), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
            auto prev = SelectObject(dc, font);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, RGB(245,248,255));
            char label[64];
            std::snprintf(label, sizeof label, "Compiling Shaders... %d%%", percent);
            RECT text{0, 0, area.right, y - 10};
            DrawTextA(dc, label, -1, &text, DT_CENTER | DT_BOTTOM | DT_SINGLELINE);
            SelectObject(dc, prev);
            DeleteObject(font);
            RECT bar{x, y + 6, x + w, y + 14};
            auto brush = (HBRUSH)GetStockObject(DC_BRUSH);
            SetDCBrushColor(dc, RGB(45,50,59));
            FillRect(dc, &bar, brush);
            bar.right = x + w * percent / 100;
            SetDCBrushColor(dc, RGB(58,191,241));
            FillRect(dc, &bar, brush);
        }
        BitBlt(screen, 0, 0, area.right, area.bottom, dc, 0, 0, SRCCOPY);
        SelectObject(dc, old);
    }
    if (buffer) DeleteObject(buffer);
    if (dc) DeleteDC(dc);
    ReleaseDC(hwnd, screen);
}
#endif
