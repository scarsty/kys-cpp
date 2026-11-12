#include "UiFlow.h"
#include "Widget.h"
#include <array>
#include <asio/bind_cancellation_slot.hpp>
#include <asio/co_spawn.hpp>
#include <asio/deferred.hpp>
#include <asio/experimental/parallel_group.hpp>

namespace
{
// 清理失敗優先於取消；只有因其他工作完成而取消的例外可以忽略。
template <std::size_t N>
void rethrowGroupFailure(const std::array<std::size_t, N>& order, const std::array<std::exception_ptr, N>& errors)
{
    for (const auto index : order)
    {
        if (!errors[index])
        {
            continue;
        }
        try
        {
            std::rethrow_exception(errors[index]);
        } catch (const asio::system_error& error)
        {
            if (error.code() != asio::error::operation_aborted)
            {
                throw;
            }
        }
    }
    if (errors[order.front()])
    {
        std::rethrow_exception(errors[order.front()]);
    }
}
}    //namespace

UiTask<UiFlow::GameExit> UiFlow::runGame(UiTask<int> workflow)
{
    assert(priority_ == UiPriority::Content && game_ && navigation_ && session_.gameNavigation_.expired());
    auto scope = navigation_;
    session_.gameNavigation_ = scope;
    const auto parent = co_await asio::this_coro::cancellation_state;
    auto parentSlot = parent.slot();
    parentSlot.assign(
        [scope](asio::cancellation_type type)
        {
            scope->cancellation.emit(type);
        });
    UiScopeExit cleanup(
        [&]
        {
            parentSlot.clear();
            session_.gameNavigation_.reset();
        });
    try
    {
        co_await asio::co_spawn(executor(), std::move(workflow),
                                asio::bind_cancellation_slot(scope->cancellation.slot(), asio::use_awaitable));
    } catch (const asio::system_error& error)
    {
        if (error.code() != asio::error::operation_aborted || session_.shutdown_ || !scope->returnToTitle)
        {
            throw;
        }
        co_return GameExit::ReturnToTitle;
    }
    if (session_.shutdown_)
    {
        throw asio::system_error(asio::error::operation_aborted);
    }
    co_return scope->returnToTitle ? GameExit::ReturnToTitle : GameExit::Completed;
}

void UiFlow::returnToTitle()
{
    assert(navigation_ && priority_ == UiPriority::Content);
    navigation_->returnToTitle = true;
    navigation_->cancellation.emit(asio::cancellation_type::all);
    throw asio::system_error(asio::error::operation_aborted);
}

UiActionScope::UiActionScope(UiFlow flow, UiPresentationState& state, Widget& view) :
    flow_(std::move(flow)), state_(state), view_(view)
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
    UiScopeExit close(
        [this]
        {
            requestClose();
            action_.reset();
        });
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
    UiScopeExit close(
        [this]
        {
            requestClose();
        });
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
        const auto [order, previewError, changeError]
            = co_await asio::experimental::make_parallel_group(
                  asio::co_spawn(flow_.executor(), invoke(flow_), asio::deferred),
                  asio::co_spawn(flow_.executor(), waitForHoverChange(revision), asio::deferred))
                  .async_wait(asio::experimental::wait_for_one(), asio::use_awaitable);
        rethrowGroupFailure(order, { previewError, changeError });
        // 預覽自然結束時，同一個目標不重複執行。
        co_await waitForHoverChange(revision);
    }
}

void UiActionScope::requestClose()
{
    if (closing_)
    {
        return;
    }
    closing_ = true;
    state_.suspendInput();
    ++Widget::input_dispatch_revision_;
    closed_.publish(true);
}

UiTask<void> UiActionScope::waitForClose()
{
    UiScopeExit close(
        [this]
        {
            requestClose();
        });
    while (!closing_)
    {
        co_await uiAwaitOutput(closed_);
    }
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

    // 群組負責取消及等待；清理可以暫停，run 返回後才解除呈現。
    const auto [order, closeError, actionError, hoverError]
        = co_await asio::experimental::make_parallel_group(
              asio::co_spawn(flow_.executor(), waitForClose(), asio::deferred),
              asio::co_spawn(flow_.executor(), runActions(), asio::deferred),
              asio::co_spawn(flow_.executor(), runHover(), asio::deferred))
              .async_wait(asio::experimental::wait_for_one(), asio::use_awaitable);
    rethrowGroupFailure(order, { closeError, actionError, hoverError });
    const auto cancellation = co_await asio::this_coro::cancellation_state;
    if (cancellation.cancelled() != asio::cancellation_type::none)
    {
        throw asio::system_error(asio::error::operation_aborted);
    }
}

bool UiActionScope::acceptsResult() const
{
    return !closing_;
}
