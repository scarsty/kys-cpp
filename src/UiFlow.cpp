#include "UiFlow.h"

UiPresentation UiFlow::present(Widget& view, bool draw, bool input, std::shared_ptr<Widget> owner)
{
    return UiPresentation(session_, view, draw, input, std::move(owner), system_);
}

UiTask<UiFlow::GameExit> UiFlow::runGame(UiTask<int> workflow)
{
    assert(!system_ && game_ && navigation_ && session_.gameNavigation_.expired());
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
    assert(navigation_ && !system_);
    navigation_->returnToTitle = true;
    navigation_->cancellation.emit(asio::cancellation_type::all);
    throw asio::system_error(asio::error::operation_aborted);
}
