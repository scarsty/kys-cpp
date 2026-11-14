#pragma once

#include "UiTask.h"
#include <chrono>
#include <concepts>
#include <cstdint>
#include <functional>
#include <type_traits>

class UiFlow;

// 同步及協程動作都由畫面工作延後呼叫；執行期間保留整個閉包。
// 可省略 UiFlow 參數，回傳 void 或 UiTask<void>。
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
// 僅由 UI 執行緒配置；零代表未註冊，識別值不重用。
std::uint64_t nextInteractionId();
}    //namespace ui

struct UiHoverOptions
{
    std::chrono::steady_clock::duration delay{ };
};

// 識別預覽註冊；工作只複製動作，不延長控制項生命週期。
struct UiHoverAction
{
    std::uint64_t id{};
    UiAction invoke;
    std::chrono::steady_clock::duration delay{ };
};
