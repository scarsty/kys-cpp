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
    asio::cancellation_signal cancellation;
    std::shared_ptr<UiActionBinding> binding;
    std::vector<std::shared_ptr<Widget>> owners;
    std::shared_ptr<void> parentInvocation;
    Kind kind = Kind::Background;
    bool pendingChange{};
    bool started{};
    bool cancelled{ };

    void cancel()
    {
        cancelled = true;
        cancellation.emit(asio::cancellation_type::all);
    }
};

UiActionScope::UiActionScope(UiFlow flow, std::shared_ptr<UiPresentationState> state) :
    flow_(std::move(flow)), state_(std::move(state))
{
}

void UiActionScope::start(Widget& view)
{
    view.action_scope_ = shared_from_this();
    if (view.open_action_)
    {
        foreground_ = true;
        enqueue(view.open_action_, Kind::Foreground);
    }
    else
    {
        ready();
    }
}

void UiActionScope::ready()
{
    if (!closing_)
    {
        state_->requestInput();
    }
}

bool UiActionScope::accept(std::shared_ptr<UiActionBinding> binding)
{
    if (closing_ || foreground_ || !state_->acceptsInput() || binding->lifetime.expired())
    {
        return false;
    }
    foreground_ = true;
    state_->suspendInput();
    ++Widget::input_dispatch_revision_;
    enqueue(std::move(binding), Kind::Foreground);
    return true;
}

void UiActionScope::enqueue(std::shared_ptr<UiActionBinding> binding, Kind kind)
{
    auto work = std::make_shared<Work>();
    work->owners = binding->owner->retainActionOwner();
    work->binding = std::move(binding);
    work->kind = kind;
    work_.push_back(work);
    if (kind == Kind::Hover)
    {
        hover_work_ = work;
    }
    // 連普通工廠也延至輸入分派結束後才呼叫。
    asio::post(flow_.executor(),
               [scope = shared_from_this(), work]
               {
                   if (scope->closing_ || work->cancelled ||
                       (work->kind == Kind::Update && (!scope->state_->active || scope->state_->blocks)))
                   {
                       scope->finished(work, {});
                       return;
                   }
                   try
                   {
                       work->started = true;
                       auto flow = scope->flow_;
                       flow.scope_ = scope;
                       flow.invocation_ = work;
                       auto task = work->kind == Kind::Update ? scope->runUpdate(std::move(flow), work->binding)
                                                              : work->binding->invoke(std::move(flow));
                       scope->spawn(work, std::move(task));
                   }
                   catch (...)
                   {
                       scope->finished(work, std::current_exception());
                   }
               });
}

UiTask<void> UiActionScope::runUpdate(UiFlow flow, std::shared_ptr<UiActionBinding> binding)
{
    const auto revision = binding->owner->interactionRevision();
    co_await binding->invoke(std::move(flow));
    if (binding->owner->interactionRevision() != revision)
    {
        state_->invalidateInput();
        Widget::cancelPointerCaptureForSubtree(binding->owner);
    }
}

void UiActionScope::spawn(std::shared_ptr<Work> work, UiTask<void> task)
{
    asio::co_spawn(flow_.executor(), std::move(task),
        asio::bind_cancellation_slot(work->cancellation.slot(),
            [scope = shared_from_this(), work](std::exception_ptr error)
            {
                scope->finished(work, error);
            }));
}

void UiActionScope::finished(const std::shared_ptr<Work>& work, std::exception_ptr error)
{
    if (error)
    {
        try
        {
            std::rethrow_exception(error);
        } catch (const asio::system_error& e)
        {
            if (e.code() == asio::error::operation_aborted && work->cancelled)
            {
                error = { };
            }
        } catch (...)
        {
        }
        if (error && !failure_)
        {
            failure_ = error;
            requestClose();
        }
    }
    std::erase(work_, work);
    if (work->kind == Kind::Foreground)
    {
        foreground_ = false;
        ready();
    }
    else if (work->kind == Kind::Update)
    {
        foreground_ = false;
    }
    else if (hover_work_.lock() == work)
    {
        hover_work_.reset();
        // 舊預覽完成非同步清理後才啟動新的預覽，避免舊結果覆寫新目標。
        if (auto next = hovered_.lock(); work->cancelled && next && !closing_ && !next->lifetime.expired()
            && next->owner->actionScope().get() == this)
        {
            enqueue(std::move(next), Kind::Hover);
        }
    }
    if (work->kind == Kind::Change && work->pendingChange && !closing_ && !work->binding->lifetime.expired() &&
        work->binding->owner->actionScope().get() == this)
        enqueue(work->binding, Kind::Change);
    notify();
}

void UiActionScope::change(std::shared_ptr<UiActionBinding> binding)
{
    if (closing_ || !state_->live || !state_->active || binding->lifetime.expired())
        return;
    for (const auto &work : work_)
    {
        if (work->kind == Kind::Change && work->binding == binding)
        {
            work->pendingChange = work->started || work->pendingChange;
            return;
        }
    }
    enqueue(std::move(binding), Kind::Change);
}

void UiActionScope::update(Widget& view)
{
    if (!closing_ && !foreground_ && view.update_action_ && state_->live && state_->active && state_->presented &&
        !state_->blocks)
    {
        foreground_ = true;
        enqueue(view.update_action_, Kind::Update);
    }
}

void UiActionScope::hover(std::shared_ptr<UiActionBinding> binding)
{
    if (binding == hovered_.lock())
    {
        return;
    }
    hovered_ = binding;
    if (auto work = hover_work_.lock())
    {
        work->cancel();
        return;
    }
    if (!closing_ && binding && !binding->lifetime.expired())
    {
        enqueue(std::move(binding), Kind::Hover);
    }
}

void UiActionScope::launch(UiTask<void> task, std::shared_ptr<void> invocation)
{
    assert(!closing_);
    auto work = std::make_shared<Work>();
    work->parentInvocation = std::move(invocation);
    work_.push_back(work);
    spawn(std::move(work), std::move(task));
}

void UiFlow::launch(UiTask<void> task)
{
    assert(scope_);
    scope_->launch(std::move(task), invocation_);
}

void UiActionScope::notify()
{
    if (auto wake = std::exchange(wake_, { }))
    {
        wake->finish({ }, true);
    }
}

void UiActionScope::requestClose()
{
    closing_ = true;
    state_->suspendInput();
    ++Widget::input_dispatch_revision_;
    notify();
}

UiTask<void> UiActionScope::wait()
{
    while (!closing_)
    {
        co_await uiAwaitValue<bool>([this](auto pending)
            {
                assert(!wake_);
                wake_ = pending;
                pending->disconnect = [this]
                {
                    wake_.reset();
                };
            });
    }
}

UiTask<void> UiActionScope::stop()
{
    requestClose();
    const auto work = work_;
    for (const auto& child : work)
    {
        child->cancel();
    }
    while (!work_.empty())
    {
        co_await uiAwaitValue<bool>([this](auto pending)
            {
                assert(!wake_);
                wake_ = pending;
                pending->disconnect = [this]
                {
                    wake_.reset();
                };
            });
    }
    if (failure_)
    {
        std::rethrow_exception(failure_);
    }
}

bool UiActionScope::acceptsResult() const
{
    return !closing_ && state_->live;
}
