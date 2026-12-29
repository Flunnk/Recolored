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
