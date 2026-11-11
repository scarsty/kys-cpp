#pragma once

#include <SDL3/SDL.h>
#include <optional>

struct UiNavigation
{
    enum Action
    {
        Left,
        Right,
        Up,
        Down,
        Next,
        Previous,
        PageUp,
        PageDown,
        First,
        Last,
    };

    Action action;
    bool repeated{};

    int dx() const
    {
        return action == Left ? -1 : action == Right ? 1 : 0;
    }
    int dy() const
    {
        return action == Up ? -1 : action == Down ? 1 : 0;
    }
    int step() const
    {
        return action == Left || action == Up || action == Previous || action == PageUp ? -1 : 1;
    }
};

// 裝置按鍵只在輸入邊界轉換；控制項與畫面使用相同的導航意圖。
enum class UiNavigationKeys
{
    Arrows,
    ArrowsAndWasd
};

inline std::optional<UiNavigation> uiNavigation(const SDL_Event &event,
                                                UiNavigationKeys keys = UiNavigationKeys::Arrows)
{
    if (event.type == SDL_EVENT_KEY_DOWN)
    {
        const bool repeat = event.key.repeat;
        switch (event.key.key)
        {
        case SDLK_LEFT:
            return UiNavigation{UiNavigation::Left, repeat};
        case SDLK_RIGHT:
            return UiNavigation{UiNavigation::Right, repeat};
        case SDLK_UP:
            return UiNavigation{UiNavigation::Up, repeat};
        case SDLK_DOWN:
            return UiNavigation{UiNavigation::Down, repeat};
        case SDLK_TAB:
            return UiNavigation{event.key.mod & SDL_KMOD_SHIFT ? UiNavigation::Previous : UiNavigation::Next, repeat};
        case SDLK_PAGEUP:
            return UiNavigation{UiNavigation::PageUp, repeat};
        case SDLK_PAGEDOWN:
            return UiNavigation{UiNavigation::PageDown, repeat};
        case SDLK_HOME:
            return UiNavigation{UiNavigation::First, repeat};
        case SDLK_END:
            return UiNavigation{UiNavigation::Last, repeat};
        default:
            break;
        }
        if (keys == UiNavigationKeys::ArrowsAndWasd)
        {
            switch (event.key.key)
            {
            case SDLK_A:
                return UiNavigation{UiNavigation::Left, repeat};
            case SDLK_D:
                return UiNavigation{UiNavigation::Right, repeat};
            case SDLK_W:
                return UiNavigation{UiNavigation::Up, repeat};
            case SDLK_S:
                return UiNavigation{UiNavigation::Down, repeat};
            default:
                break;
            }
        }
    }
    if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN)
    {
        switch (event.gbutton.button)
        {
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
            return UiNavigation{UiNavigation::Left};
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
            return UiNavigation{UiNavigation::Right};
        case SDL_GAMEPAD_BUTTON_DPAD_UP:
            return UiNavigation{UiNavigation::Up};
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
            return UiNavigation{UiNavigation::Down};
        default:
            break;
        }
    }
    return {};
}
