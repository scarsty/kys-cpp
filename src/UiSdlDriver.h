#pragma once
#include <SDL3/SDL_events.h>
#include <deque>
#include <mutex>
#include <set>
#include <string>
#include <tuple>

class UiSession;

// SDL owns text pointers only during AppEvent. Copy text until synchronous routing.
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
    bool dispatchOne(UiSession& session);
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
