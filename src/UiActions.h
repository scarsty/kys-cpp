#pragma once

#include "UiTask.h"
#include <cstdint>
#include <functional>

class Widget;
class UiFlow;
class UiActionScope;

using UiAction = std::function<UiTask<void>(UiFlow)>;

// 識別預覽註冊；工作只複製動作，不延長控制項生命週期。
struct UiHoverAction
{
    std::uint64_t id{};
    UiAction invoke;
};

namespace ui
{
// 明確保留協程 lambda 的閉包；每次呼叫各自複製，直到該次工作結束。
template <class Callable, class... Args>
    requires(sizeof...(Args) > 0)
UiTask<void> co_invoke(Callable callable, Args... args)
{
    co_await callable(std::move(args)...);
}

}    //namespace ui
