#include "UiSdlDriver.h"
#include "Audio.h"
#include "Engine.h"
#include "UiSession.h"

SDL_Event& UiEvent::unpack()
{
    if (event.type == SDL_EVENT_TEXT_INPUT) event.text.text = text.c_str();
    if (event.type == SDL_EVENT_TEXT_EDITING) event.edit.text = text.c_str();
    return event;
}

void UiSdlDriver::enqueue(const SDL_Event& event)
{
    // Joysticks are sampled by the scene each tick. Axis traffic must not queue ahead of buttons.
    if (event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) return;
    UiEvent copy{event};
    if (event.type == SDL_EVENT_TEXT_INPUT && event.text.text) copy.text = event.text.text;
    if (event.type == SDL_EVENT_TEXT_EDITING && event.edit.text) copy.text = event.edit.text;
    std::lock_guard lock(mutex_);
    if (event.type == SDL_EVENT_MOUSE_MOTION && !pending_.empty() && pending_.back().event.type == event.type)
        pending_.back() = std::move(copy);
    else
        pending_.push_back(std::move(copy));
}

bool UiSdlDriver::dispatchOne(UiSession& session)
{
    UiEvent input;
    {
        std::lock_guard lock(mutex_);
        if (pending_.empty()) return false;
        input = std::move(pending_.front());
        pending_.pop_front();
    }
    if (!handleGlobal(session, input.event) && eligible(input.event)) session.offer(std::move(input));
    return true;
}

bool UiSdlDriver::handleGlobal(UiSession& session, const SDL_Event& event)
{
    switch (event.type)
    {
    case SDL_EVENT_QUIT:
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        session.requestClose();
        break;
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_MAXIMIZED:
    case SDL_EVENT_WINDOW_RESTORED:
        Engine::getInstance()->resizeRenderTexturesToWindow();
        session.windowResized();
        break;
    case SDL_EVENT_GAMEPAD_ADDED:
    case SDL_EVENT_GAMEPAD_REMOVED:
        Engine::getInstance()->checkGameControllers();
        break;
    case SDL_EVENT_DID_ENTER_BACKGROUND:
        Audio::getInstance()->pauseMusic();
        [[fallthrough]];
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        focused_ = false;
        held_.clear();
        session.flushInput();
        break;
    case SDL_EVENT_DID_ENTER_FOREGROUND:
        Audio::getInstance()->resumeMusic();
        [[fallthrough]];
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        focused_ = true;
        session.flushInput();
        break;
    default:
        return false;
    }
    return true;
}

void UiSdlDriver::inputTransition()
{
    cutoff_ = SDL_GetTicksNS();
    rejected_ = held_;
}

bool UiSdlDriver::eligible(const SDL_Event& e)
{
    const bool current = focused_ && (!e.common.timestamp || e.common.timestamp >= cutoff_);
    Button button;
    bool down;
    switch (e.type)
    {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        down = e.type == SDL_EVENT_KEY_DOWN;
        button = {SDL_EVENT_KEY_DOWN, e.key.which, e.key.scancode};
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        down = e.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        button = {SDL_EVENT_MOUSE_BUTTON_DOWN, e.button.which, e.button.button};
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        down = e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        button = {SDL_EVENT_GAMEPAD_BUTTON_DOWN, e.gbutton.which, e.gbutton.button};
        break;
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_WHEEL:
    case SDL_EVENT_TEXT_INPUT:
    case SDL_EVENT_TEXT_EDITING:
        return current;
    default:
        return false;
    }
    if (down)
    {
        held_.insert(button);
        if (!current) rejected_.insert(button);
        return current && !rejected_.contains(button);
    }
    held_.erase(button);
    return !rejected_.erase(button) && current;
}
