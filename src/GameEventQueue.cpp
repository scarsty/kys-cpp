#include "GameEventQueue.h"
#include <cstring>

GameEventQueue::Entry::Entry(SDL_Event e) : event(e)
{
    // A nested run can pump SDL again while its caller is still using this event.
    const char** text = nullptr;
    if (e.type == SDL_EVENT_TEXT_INPUT) { text = &event.text.text; }
    if (e.type == SDL_EVENT_TEXT_EDITING) { text = &event.edit.text; }
    if (text && *text)
    {
        const auto size = std::strlen(*text) + 1;
        text_ = std::make_unique<char[]>(size);
        std::memcpy(text_.get(), *text, size);
        *text = text_.get();
    }
}

GameEventQueue& GameEventQueue::instance()
{
    static GameEventQueue queue;
    return queue;
}

void GameEventQueue::pump()
{
    SDL_Event e;
    while (SDL_PollEvent(&e))
    {
#ifdef __EMSCRIPTEN__
        // SDL's browser backend reports document visibility as window show/hide.
        if (e.type == SDL_EVENT_WINDOW_HIDDEN) { e.type = SDL_EVENT_DID_ENTER_BACKGROUND; }
        else if (e.type == SDL_EVENT_WINDOW_SHOWN) { e.type = SDL_EVENT_DID_ENTER_FOREGROUND; }
#endif
        switch (e.type)
        {
        case SDL_EVENT_MOUSE_MOTION:
            if (e.motion.state == 0 && !pending_.empty())
            {
                auto& previous = pending_.back().event;
                if (previous.type == SDL_EVENT_MOUSE_MOTION && previous.motion.state == 0
                    && previous.motion.which == e.motion.which && previous.motion.windowID == e.motion.windowID)
                {
                    e.motion.xrel += previous.motion.xrel;
                    e.motion.yrel += previous.motion.yrel;
                    previous = e;
                    continue;
                }
            }
            break;
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
        case SDL_EVENT_TEXT_EDITING:
        case SDL_EVENT_TEXT_INPUT:
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
        case SDL_EVENT_MOUSE_WHEEL:
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
        case SDL_EVENT_DID_ENTER_BACKGROUND:
        case SDL_EVENT_WILL_ENTER_FOREGROUND:
        case SDL_EVENT_DID_ENTER_FOREGROUND:
        case SDL_EVENT_GAMEPAD_ADDED:
        case SDL_EVENT_GAMEPAD_REMOVED:
        case SDL_EVENT_WINDOW_RESIZED:
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_FOCUS_LOST:
        case SDL_EVENT_WINDOW_MAXIMIZED:
        case SDL_EVENT_WINDOW_RESTORED:
            break;
        default:
            continue;
        }
        pending_.emplace_back(e);
    }
}

std::optional<GameEventQueue::Entry> GameEventQueue::pop()
{
    if (pending_.empty()) { return std::nullopt; }
    auto next = std::move(pending_.front());
    pending_.pop_front();
    return next;
}

void GameEventQueue::flush()
{
    pending_.clear();
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
}
