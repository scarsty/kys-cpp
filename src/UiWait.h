#pragma once

#include "UiOutput.h"
#include "UiTask.h"

#include <asio/any_completion_handler.hpp>
#include <asio/async_result.hpp>
#include <asio/post.hpp>
#include <asio/this_coro.hpp>
#include <asio/use_awaitable.hpp>
#include <cassert>
#include <optional>

// 等待中的協程擁有完成處理器；解除輸出與取消註冊後，才排程恢復。
template <class T> UiTask<T> uiAwaitOutput(UiOutput<T>& output)
{
    const auto executor = co_await asio::this_coro::executor;
    auto& binding = output.binding();
    assert(!binding.accept);
    asio::any_completion_handler<void(asio::error_code, std::optional<T>)> receiver;
    const auto complete = [&](asio::error_code error, std::optional<T> value = { })
    {
        binding.accept = { };
        auto handler = std::move(receiver);
        asio::get_associated_cancellation_slot(handler).clear();
        asio::post(executor,
                   [handler = std::move(handler), error, value = std::move(value)]() mutable
                   {
                       handler(error, std::move(value));
                   });
    };
    UiScopeExit disconnect(
        [&]
        {
            if (receiver)
            {
                asio::get_associated_cancellation_slot(receiver).clear();
                binding.accept = { };
            }
        });
    auto value = co_await asio::async_initiate<decltype(asio::use_awaitable), void(asio::error_code, std::optional<T>)>(
        [&](auto handler)
        {
            receiver = std::move(handler);
            binding.accept = [&](T value)
            {
                complete({ }, std::move(value));
                return true;
            };
            auto slot = asio::get_associated_cancellation_slot(receiver);
            if (slot.is_connected())
            {
                slot.assign(
                    [&](asio::cancellation_type type)
                    {
                        if (type != asio::cancellation_type::none)
                        {
                            complete(asio::error::operation_aborted);
                        }
                    });
            }
        },
        asio::use_awaitable);
    // 完成已排程但尚未恢復時，取消仍須中止此等待。
    const auto cancellation = co_await asio::this_coro::cancellation_state;
    if (cancellation.cancelled() != asio::cancellation_type::none)
    {
        throw asio::system_error(asio::error::operation_aborted);
    }
    assert(value);
    co_return std::move(*value);
}
