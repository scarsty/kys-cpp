#pragma once
#include <SDL3/SDL_events.h>
#include <deque>
#include <mutex>
#include <set>
#include <string>
#include <tuple>

class UiSession;

// Text in SDL_AppEvent is borrowed. Keep its storage alongside the event until
// the handler (including any modal it awaits) returns.
struct UiEvent
{
    SDL_Event event{};
    std::string text;
    bool synthetic{};
    SDL_Event& unpack();
};

class UiSdlDriver
{
public:
    void enqueue(const SDL_Event& event);
    void dispatch(UiSession& session);
    void inputTransition();
    bool focused() const { return focused_; }

private:
    bool handleGlobal(UiSession& session, const SDL_Event& event);
    bool eligible(const SDL_Event& event);
    std::mutex mutex_;
    std::deque<UiEvent> pending_;
    using Button = std::tuple<Uint32, Uint32, int>;
    std::set<Button> held_, rejected_;
    Uint64 cutoff_{};
    bool focused_{true};
};
