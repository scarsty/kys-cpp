#pragma once
#include <algorithm>
#include <ranges>
#include <vector>

enum class UiPriority { Content, System };
enum class UiLayer { Screen, InputOnly, Decoration };

template<class Presentation>
class UiLayers
{
public:
    struct Entry
    {
        Presentation* presentation;
        UiLayer layer;
        UiPriority priority;
    };

    bool mount(Presentation& presentation, UiLayer layer, UiPriority priority)
    {
        auto* previous = owner();
        entries_.push_back({&presentation, layer, priority});
        return previous != owner();
    }

    bool unmount(Presentation& presentation)
    {
        const bool focused = owner() == &presentation;
        std::erase_if(entries_, [&](const Entry& e) { return e.presentation == &presentation; });
        return focused;
    }

    Presentation* owner() const
    {
        for (auto priority : {UiPriority::System, UiPriority::Content})
            for (const auto& entry : entries_ | std::views::reverse)
                if (entry.priority == priority && entry.layer != UiLayer::Decoration) return entry.presentation;
        return nullptr;
    }

    const auto& entries() const { return entries_; }

private:
    std::vector<Entry> entries_;
};
