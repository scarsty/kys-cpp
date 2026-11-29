#pragma once
#include "UiSdlInput.h"
#include <SDL3/SDL_timer.h>
#include <deque>
#include <mutex>

class UiSession;

class UiSdlDriver
{
public:
    void enqueue(const SDL_Event& event);
    bool dispatchOne(UiSession& session);
    void inputTransition() { focus_.transition(SDL_GetTicksNS()); }
    const UiInputFocus& inputFocus() const { return focus_; }
    bool focused() const { return focus_.focused(); }
    void setRenderMessage(bool enabled) { renderMessage_ = enabled; }
    void present();

private:
    bool handleGlobal(UiSession& session, Uint32 type);
    std::mutex mutex_;
    std::deque<UiSdlInput> pending_;
    UiInputFocus focus_;
    double lastPresent_{};
    bool renderMessage_{};
};
