#pragma once

#include "SDL3/SDL_events.h"
#include <deque>
#include <optional>
#include <vector>

class GameEventQueue
{
public:
    struct Entry
    {
        explicit Entry(SDL_Event e);
        Entry(Entry&&) noexcept = default;
        Entry& operator=(Entry&&) noexcept = default;
        SDL_Event event;

    private:
        std::vector<char> text_;
    };

    static GameEventQueue& instance();
    void pump();
    std::optional<Entry> pop();
    void flush();

private:
    std::deque<Entry> pending_;
};
