#include "UiFlow.h"
#include "Widget.h"
#include <algorithm>
#include <asio/bind_cancellation_slot.hpp>
#include <asio/co_spawn.hpp>

UiTask<UiFlow::GameExit> UiFlow::runGame(UiTask<int> workflow)
{
    assert(priority_ == UiPriority::Content && game_ && navigation_ && session_.gameNavigation_.expired());
    auto scope = navigation_;
    session_.gameNavigation_ = scope;
    const auto parent = co_await asio::this_coro::cancellation_state;
    auto parentSlot = parent.slot();
    parentSlot.assign([scope](asio::cancellation_type type)
        {
            scope->cancellation.emit(type);
        });
    UiScopeExit cleanup([&]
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
        if (error.code() != asio::error::operation_aborted || session_.shutdown_
            || !scope->returnToTitle)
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

struct UiActionScope::Work
{
    UiAction action;
    Kind kind{};
    asio::cancellation_signal cancellation;
    bool cancelled{};

    void cancel()
    {
        cancelled = true;
        cancellation.emit(asio::cancellation_type::all);
    }
};

UiActionScope::UiActionScope(UiFlow flow, UiPresentationState& state, Widget& view)
    : flow_(std::move(flow)), state_(state), view_(view), wake_(flow_.executor())
{
    assert(!view_.action_scope_);
    view_.action_scope_ = this;
}

UiActionScope::~UiActionScope()
{
    assert(work_.empty());
    view_.action_scope_ = nullptr;
}

void UiActionScope::start()
{
    if (view_.open_action_)
    {
        foreground_ = true;
        enqueue(view_.open_action_, Kind::Foreground);
    }
    else
        ready();
}

void UiActionScope::ready()
{
    if (!closing_)
        state_.requestInput();
}

bool UiActionScope::accept(Widget& source, const UiAction& action)
{
    if (closing_ || foreground_ || !state_.acceptsInput() || !view_.containsPointerTarget(&source))
        return false;
    foreground_ = true;
    state_.suspendInput();
    ++Widget::input_dispatch_revision_;
    enqueue(action, Kind::Foreground);
    return true;
}

void UiActionScope::enqueue(UiAction action, Kind kind)
{
    auto owned = std::make_unique<Work>();
    owned->action = std::move(action);
    owned->kind = kind;
    auto* work = owned.get();
    work_.push_back(std::move(owned));
    if (kind == Kind::Hover)
        hover_work_ = work;
    // 工廠也延至輸入分派結束後才呼叫；stop 會等待此筆工作完成。
    asio::post(flow_.executor(),
               [this, work]
               {
                   if (closing_ || work->cancelled ||
                       (work->kind == Kind::Update && (!state_.active || state_.blocks)))
                   {
                       finished(*work, {});
                       return;
                   }
                   asio::co_spawn(flow_.executor(), invoke(*work),
                                  asio::bind_cancellation_slot(work->cancellation.slot(),
                                                               [this, work](std::exception_ptr error)
                                                               {
                                                                   finished(*work, error);
                                                               }));
               });
}

UiTask<void> UiActionScope::invoke(Work& work)
{
    const auto revision = view_.interactionRevision();
    co_await work.action(flow_);
    if (work.kind == Kind::Update && view_.interactionRevision() != revision)
    {
        state_.invalidateInput();
        Widget::cancelPointerCaptureForSubtree(&view_);
    }
}

void UiActionScope::finished(Work& work, std::exception_ptr error)
{
    if (error)
    {
        try
        {
            std::rethrow_exception(error);
        }
        catch (const asio::system_error& e)
        {
            if (e.code() == asio::error::operation_aborted && work.cancelled)
                error = {};
        }
        catch (...)
        {
        }
        if (error && !failure_)
        {
            failure_ = error;
            requestClose();
        }
    }
    const auto kind = work.kind;
    const bool retarget = &work == hover_work_ && work.cancelled;
    if (&work == hover_work_)
        hover_work_ = nullptr;
    std::erase_if(work_,
                  [&](const auto& owned)
                  {
                      return owned.get() == &work;
                  });
    if (kind == Kind::Foreground)
    {
        foreground_ = false;
        ready();
    }
    else if (kind == Kind::Update)
        foreground_ = false;
    else if (retarget && hovered_.invoke && !closing_)
        enqueue(hovered_.invoke, Kind::Hover);
    notify();
}

void UiActionScope::update()
{
    if (!closing_ && !foreground_ && view_.update_action_ && state_.live && state_.active &&
        state_.presented && !state_.blocks)
    {
        foreground_ = true;
        enqueue(view_.update_action_, Kind::Update);
    }
}

void UiActionScope::hover(UiHoverAction action)
{
    if (action.id == hovered_.id)
        return;
    hovered_ = std::move(action);
    if (hover_work_)
    {
        hover_work_->cancel();
        return;
    }
    if (!closing_ && hovered_.invoke)
        enqueue(hovered_.invoke, Kind::Hover);
}

void UiActionScope::notify()
{
    wake_.cancel();
}

void UiActionScope::requestClose()
{
    closing_ = true;
    hovered_ = {};
    state_.suspendInput();
    ++Widget::input_dispatch_revision_;
    notify();
}

UiTask<void> UiActionScope::changed()
{
    wake_.expires_at(std::chrono::steady_clock::time_point::max());
    asio::error_code error;
    co_await wake_.async_wait(asio::redirect_error(asio::use_awaitable, error));
    const auto cancellation = co_await asio::this_coro::cancellation_state;
    if (cancellation.cancelled() != asio::cancellation_type::none)
        throw asio::system_error(asio::error::operation_aborted);
    if (error && error != asio::error::operation_aborted)
        throw asio::system_error(error);
}

UiTask<void> UiActionScope::wait()
{
    while (!closing_)
        co_await changed();
}

UiTask<void> UiActionScope::stop()
{
    requestClose();
    for (const auto& work : work_)
        work->cancel();
    while (!work_.empty())
        co_await changed();
    if (failure_)
        std::rethrow_exception(failure_);
}

bool UiActionScope::acceptsResult() const
{
    return !closing_ && state_.live;
}
