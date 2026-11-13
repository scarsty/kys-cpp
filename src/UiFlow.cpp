#include "UiFlow.h"
#include "Widget.h"
#include <boost/cobalt/race.hpp>

UiTask<void> UiFlow::runGame(UiTask<int> workflow)
{
    assert(priority_ == UiPriority::Content && game_ && navigation_ && session_.gameNavigation_.expired());
    auto scope = navigation_;
    session_.gameNavigation_ = scope;
    UiScopeExit cleanup(
        [&]
        {
            session_.gameNavigation_.reset();
        });
    co_await boost::cobalt::left_race(scope->returnRequested.wait(), std::move(workflow));
}

void UiFlow::returnToTitle()
{
    assert(navigation_ && priority_ == UiPriority::Content);
    navigation_->returnRequested.offer(true);
}

UiActionScope::UiActionScope(UiFlow flow, Widget& view) : flow_(std::move(flow)), view_(view)
{
    assert(!view_.action_scope_);
    view_.action_scope_ = this;
}

UiActionScope::~UiActionScope()
{
    view_.action_scope_ = nullptr;
}

bool UiActionScope::accept(const UiAction& action)
{
    if (flow_.session_.interactiveView() != &view_)
    {
        UiDiagnostics::record(UiDecision::ActionRejected, &view_, flow_.session_.inputGate(&view_));
        return false;
    }
    UiDiagnostics::record(UiDecision::ActionAccepted, &view_);
    flow_.session_.cancelInputGestures();
    return input_.offer(action);
}

UiTask<void> UiActionScope::runActions()
{
    if (auto initialize = view_.open_action_)
    {
        co_await initialize(flow_);
    }
    for (;;)
    {
        auto action = co_await input_.wait();
        co_await ui::cancellation_point();
        assert(!Widget::input_dispatch_);
        co_await action(flow_);
    }
}

void UiActionScope::hover(UiHoverAction action)
{
    if (action.id == hovered_.id)
    {
        return;
    }
    hovered_ = std::move(action);
    hoverChanged_.offer(true);
}

UiTask<void> UiActionScope::waitForHoverChange(std::uint64_t target)
{
    while (hovered_.id == target)
    {
        co_await hoverChanged_.wait();
    }
}

UiTask<void> UiActionScope::runHover()
{
    for (;;)
    {
        co_await ui::cancellation_point();
        const auto target = hovered_.id;
        if (!hovered_.invoke)
        {
            co_await waitForHoverChange(target);
            continue;
        }
        auto invoke = hovered_.invoke;
        // 換目標先取消並等待舊預覽清理，再讀取最新目標。
        co_await boost::cobalt::left_race(invoke(flow_), waitForHoverChange(target));
        // 預覽自然結束時，同一個目標不重複執行。
        co_await waitForHoverChange(target);
    }
}
