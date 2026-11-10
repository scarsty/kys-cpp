#pragma once

#include "UiSession.h"
#include "Widget.h"
#include <variant>

struct BattleFrameTick
{
    std::chrono::steady_clock::time_point time;
    std::uint64_t generation{ };
};

// 戰鬥流程的單一等待點：目前介面的指令或一次模擬節拍。
template <class Command>
class BattleInbox
{
public:
    using Event = std::variant<BattleFrameTick, Command>;

    explicit BattleInbox(std::function<bool()> canAdvance) : canAdvance_(std::move(canAdvance))
    {
    }

    template <class T> UiTask<Event> waitFor(UiPresentation& screen, UiOutput<T>& output)
    {
        const auto state = screen.state_;
        const auto revision = screen.view_->interactionRevision();
        if (state->layoutRevision != revision)
        {
            state->tickOnly = false;
            ++state->generation;
            state->layoutRevision = revision;
        }
        for (;;)
        {
            auto event = co_await uiAwaitValue<Event>(
                [state, binding = output.binding(), canAdvance = canAdvance_](auto pending)
                {
                    assert(state->live && !state->waiting && !binding->accept);
                    state->waiting = true;
                    if (!state->tickOnly)
                    {
                        state->rearm = true;
                        state->armed = false;
                        state->presented = false;
                        state->acquiring = false;
                    }
                    state->cancelWait = [pending]
                    {
                        pending->finish(asio::error::operation_aborted);
                    };
                    pending->disconnect = [state, binding]
                    {
                        binding->accept = { };
                        state->frameWait = { };
                        state->cancelWait = { };
                        state->waiting = false;
                        if (!state->tickOnly)
                        {
                            state->armed = false;
                        }
                    };
                    binding->accept = [state, pending](T value)
                    {
                        if (!state->live || !state->active || !state->armed || state->blocks)
                        {
                            return false;
                        }
                        state->tickOnly = false;
                        state->armed = false;
                        UiPresentation::decisionAccepted();
                        pending->finish({ }, Event{ std::in_place_type<Command>, std::move(value) });
                        return true;
                    };
                    state->frameWait = [state, pending, canAdvance]
                    {
                        if (pending->finished || !state->active || !state->presented || state->blocks || !canAdvance())
                        {
                            return;
                        }
                        state->tickOnly = true;
                        pending->finish({ }, Event{ BattleFrameTick{ std::chrono::steady_clock::now(), state->generation } });
                    };
                });
            if (const auto* tick = std::get_if<BattleFrameTick>(&event))
            {
                if (!state->active || tick->generation != state->generation || !canAdvance_())
                {
                    continue;
                }
            }
            co_return event;
        }
    }

private:
    std::function<bool()> canAdvance_;
};
