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
        return false;
    }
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
    hoverGeneration_ = ui::nextInteractionId();
    hoverChanged_.offer(true);
}

void UiActionScope::invalidateHover(const Widget& subtree)
{
    if (!hovered_.id)
    {
        return;
    }
    const auto contains = [&](this auto&& visit, const Widget& widget) -> bool
    {
        if (widget.hover_action_.id == hovered_.id)
        {
            return true;
        }
        for (const auto& child : widget.childs_)
        {
            if (visit(*child))
            {
                return true;
            }
        }
        return false;
    };
    if (contains(subtree))
    {
        hover({ });
    }
}

UiTask<void> UiActionScope::waitForHoverChange(std::uint64_t generation)
{
    while (hoverGeneration_ == generation)
    {
        co_await hoverChanged_.wait();
    }
}

UiTask<void> UiActionScope::invokeHover(UiHoverAction action, std::uint64_t generation)
{
    if (action.delay > std::chrono::steady_clock::duration::zero())
    {
        co_await flow_.delay(action.delay);
    }
    // Even if the timer is already queued for completion, a stale hover preview must not start.
    if (hoverGeneration_ == generation)
    {
        co_await action.invoke(flow_);
    }
}

UiTask<void> UiActionScope::runHover()
{
    for (;;)
    {
        co_await ui::cancellation_point();
        const auto generation = hoverGeneration_;
        if (!hovered_.invoke)
        {
            co_await waitForHoverChange(generation);
            continue;
        }
        // When the target changes, cancel and await cleanup of the previous preview before reading the new target.
        co_await boost::cobalt::left_race(invokeHover(hovered_, generation), waitForHoverChange(generation));
        // Do not re-run the preview for the same target after it ends naturally.
        co_await waitForHoverChange(generation);
    }
}
