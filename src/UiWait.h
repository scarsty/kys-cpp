#pragma once

#include "UiOutput.h"
#include "UiTask.h"

#include <asio/associated_cancellation_slot.hpp>
#include <asio/associated_executor.hpp>
#include <asio/async_result.hpp>
#include <asio/post.hpp>
#include <asio/redirect_error.hpp>
#include <asio/this_coro.hpp>
#include <asio/use_awaitable.hpp>
#include <cassert>
#include <optional>

// 操作狀態獨立於控制項及協程框架；完成一律送回執行器的安全點。
template <class T>
struct UiPendingValue : std::enable_shared_from_this<UiPendingValue<T>>
{
    std::function<void(asio::error_code, std::optional<T>)> complete;
    std::function<void()> disconnect;
    bool finished{ };

    void finish(asio::error_code error, std::optional<T> value = { })
    {
        if (finished)
        {
            return;
        }
        const auto keepAlive = this->shared_from_this();
        finished = true;
        if (disconnect)
        {
            disconnect();
        }
        auto deliver = std::move(complete);
        deliver(error, std::move(value));
    }
};

template <class T, class Subscribe>
UiTask<T> uiAwaitValue(Subscribe subscribe)
{
    const auto executor = co_await asio::this_coro::executor;
    asio::error_code error;
    auto token = asio::redirect_error(asio::use_awaitable, error);
    auto value = co_await asio::async_initiate<decltype(token),
                                               void(asio::error_code, std::optional<T>)>(
        [executor, subscribe = std::move(subscribe)](auto handler) mutable
        {
            using Handler = decltype(handler);
            auto pending = std::make_shared<UiPendingValue<T>>();
            auto receiver = std::make_shared<Handler>(std::move(handler));
            auto slot = asio::get_associated_cancellation_slot(*receiver);
            const auto destination = asio::get_associated_executor(*receiver, executor);
            pending->complete = [receiver, destination, slot](asio::error_code failure,
                                                              std::optional<T> result) mutable
            {
                if (slot.is_connected())
                {
                    slot.clear();
                }
                asio::post(destination,
                           [receiver, failure, result = std::move(result)]() mutable
                           {
                               (*receiver)(failure, std::move(result));
                           });
            };
            subscribe(pending);
            if (slot.is_connected() && !pending->finished)
            {
                slot.assign([pending](asio::cancellation_type type)
                            {
                                if (type != asio::cancellation_type::none)
                                {
                                    pending->finish(asio::error::operation_aborted);
                                }
                            });
            }
        },
        token);
    const auto cancellation = co_await asio::this_coro::cancellation_state;
    if (cancellation.cancelled() != asio::cancellation_type::none)
    {
        throw asio::system_error(asio::error::operation_aborted);
    }
    if (error)
    {
        throw asio::system_error(error);
    }
    assert(value);
    co_return std::move(*value);
}

template <class T>
UiTask<T> uiAwaitOutput(UiOutput<T>& output)
{
    co_return co_await uiAwaitValue<T>([binding = output.binding()](auto pending)
                                       {
                                           assert(!binding->accept);
                                           pending->disconnect = [binding]
                                           {
                                               binding->accept = { };
                                           };
                                           binding->accept = [pending](T value)
                                           {
                                               pending->finish({ }, std::move(value));
                                               return true;
                                           };
                                       });
}
