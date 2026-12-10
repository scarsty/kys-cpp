#ifndef KYS_SRC_UI_ACTIONS_H
#define KYS_SRC_UI_ACTIONS_H

#include "UiTask.h"
#include <chrono>
#include <concepts>
#include <cstdint>
#include <functional>
#include <type_traits>

class UiFlow;

// Both synchronous and coroutine actions are invoked lazily by screen tasks; the closure stays alive while running.
// May omit the UiFlow parameter and return void or UiTask<void>.
class UiAction
{
public:
    UiAction() = default;

    template <class Callable>
        requires(!std::same_as<std::remove_cvref_t<Callable>, UiAction>
            && (std::invocable<Callable&, const UiFlow&> || std::invocable<Callable&>))
    UiAction(Callable&& callable) :
        invoke_([callable = std::forward<Callable>(callable)](const UiFlow& flow) mutable -> UiTask<void>
            {
                auto invoke = [&]() -> decltype(auto)
                {
                    if constexpr (std::invocable<decltype(callable)&, const UiFlow&>)
                    {
                        return std::invoke(callable, flow);
                    }
                    else
                    {
                        return std::invoke(callable);
                    }
                };
                if constexpr (std::is_void_v<decltype(invoke())>)
                {
                    invoke();
                    return boost::cobalt::noop{ };
                }
                else
                {
                    static_assert(std::same_as<decltype(invoke()), UiTask<void>>);
                    return invoke();
                }
            })
    {
    }

    explicit operator bool() const { return static_cast<bool>(invoke_); }

    UiTask<void> operator()(const UiFlow& flow) const { return invoke_(flow); }

private:
    std::function<UiTask<void>(const UiFlow&)> invoke_;
};

namespace ui
{
// Allocated on the UI thread only; 0 means unregistered and IDs are never reused.
std::uint64_t nextInteractionId();
}    //namespace ui

struct UiHoverOptions
{
    std::chrono::steady_clock::duration delay{ };
};

// Identifies a hover-preview registration; tasks copy the action without extending widget lifetime.
struct UiHoverAction
{
    std::uint64_t id{};
    UiAction invoke;
    std::chrono::steady_clock::duration delay{ };
};

#endif // KYS_SRC_UI_ACTIONS_H
