#pragma once

#include "SDL3/SDL_events.h"
#include <deque>
#include <memory>
#include <optional>

class GameEventQueue
{
public:
    struct Entry
    {
        explicit Entry(SDL_Event e);
        SDL_Event event;

    private:
        std::unique_ptr<char[]> text_;
    };

    static GameEventQueue& instance();
    void pump();
    std::optional<Entry> pop();
    void flush();

private:
    std::deque<Entry> pending_;
};
