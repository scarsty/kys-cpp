#pragma once

#include "UiTask.h"
#include <functional>
#include <memory>

class Widget;
class UiFlow;
class UiActionScope;

using UiAction = std::function<UiTask<void>(UiFlow)>;

// 註冊不擁有控制項；接受操作時才保留擁有者及其祖先。
struct UiActionBinding
{
    Widget* owner{ };
    std::weak_ptr<void> lifetime;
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
