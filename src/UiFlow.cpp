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
    co_await boost::cobalt::left_race(uiAwaitOutput(scope->returnRequested), std::move(workflow));
}

void UiFlow::returnToTitle()
{
    assert(navigation_ && priority_ == UiPriority::Content);
    navigation_->returnRequested.publish(true);
}

UiActionScope::UiActionScope(UiFlow flow, UiPresentationState& state, Widget& view) :
    flow_(std::move(flow)),
    state_(state),
    view_(view)
{
    assert(!view_.action_scope_);
    view_.action_scope_ = this;
}

UiActionScope::~UiActionScope()
{
    view_.action_scope_ = nullptr;
}

void UiActionScope::ready()
{
    if (!closing_)
    {
        state_.requestInput();
    }
}

bool UiActionScope::accept(Widget& source, const UiAction& action)
{
    if (closing_ || busy() || !state_.acceptsInput() || !view_.containsPointerTarget(&source))
    {
        return false;
    }
    state_.suspendInput();
    ++Widget::input_dispatch_revision_;
    enqueue(action, Kind::Foreground);
    return true;
}

void UiActionScope::enqueue(UiAction action, Kind kind)
{
    assert(!action_);
    action_.emplace(std::move(action), kind);
    // 等待器排程恢復，工廠因此在同步輸入分派結束後才呼叫。
    actionReady_.publish(true);
}

UiTask<void> UiActionScope::runActions()
{
    while (!closing_)
    {
        if (!action_)
        {
            co_await uiAwaitOutput(actionReady_);
        }
        if (closing_)
        {
            break;
        }
        const auto kind = action_->kind;
        if (kind == Kind::Update && (!state_.active || state_.blocks))
        {
            action_.reset();
            continue;
        }
        const auto revision = view_.interactionRevision();
        // 保留動作至 await 結束，忙碌狀態及閉包生命週期由同一個欄位決定。
        co_await action_->invoke(flow_);
        if (kind == Kind::Update && view_.interactionRevision() != revision)
        {
            state_.invalidateInput();
            Widget::cancelPointerCaptureForSubtree(&view_);
        }
        action_.reset();
        if (kind == Kind::Foreground)
        {
            ready();
        }
    }
}

void UiActionScope::update()
{
    if (!closing_ && !busy() && view_.update_action_ && state_.active && state_.presented && !state_.blocks)
    {
        enqueue(view_.update_action_, Kind::Update);
    }
}

void UiActionScope::hover(UiHoverAction action)
{
    if (closing_ || action.id == hovered_.id)
    {
        return;
    }
    hovered_ = std::move(action);
    ++hoverRevision_;
    hoverChanged_.publish(true);
}

UiTask<void> UiActionScope::waitForHoverChange(std::uint64_t revision)
{
    while (hoverRevision_ == revision)
    {
        co_await uiAwaitOutput(hoverChanged_);
    }
}

UiTask<void> UiActionScope::runHover()
{
    while (!closing_)
    {
        const auto revision = hoverRevision_;
        if (!hovered_.invoke)
        {
            co_await waitForHoverChange(revision);
            continue;
        }
        auto invoke = hovered_.invoke;
        // 換目標先取消並等待舊預覽清理，再讀取最新目標。
        co_await boost::cobalt::left_race(invoke(flow_), waitForHoverChange(revision));
        // 預覽自然結束時，同一個目標不重複執行。
        co_await waitForHoverChange(revision);
    }
}

void UiActionScope::requestClose()
{
    closing_ = true;
    state_.suspendInput();
    ++Widget::input_dispatch_revision_;
    closed_.publish(true);
}

UiTask<void> UiActionScope::run()
{
    if (view_.open_action_)
    {
        enqueue(view_.open_action_, Kind::Foreground);
    }
    else
    {
        ready();
    }

    co_await boost::cobalt::left_race(uiAwaitOutput(closed_), runActions(), runHover());
}
