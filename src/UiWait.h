#pragma once

#include "UiOutput.h"
#include "UiTask.h"

#include <boost/asio/any_completion_handler.hpp>
#include <boost/asio/async_result.hpp>
#include <boost/asio/post.hpp>
#include <boost/cobalt/op.hpp>
#include <boost/cobalt/this_coro.hpp>
#include <cassert>
#include <optional>

// 等待中的協程擁有完成處理器；解除輸出與取消註冊後，才排程恢復。
template <class T> UiTask<T> uiAwaitOutput(UiOutput<T>& output)
{
    const auto executor = co_await boost::cobalt::this_coro::executor;
    auto& binding = output.binding();
    assert(!binding.accept);
    boost::asio::any_completion_handler<void(boost::system::error_code, std::optional<T>)> receiver;
    const auto complete = [&](boost::system::error_code error, std::optional<T> value = { })
    {
        binding.accept = { };
        auto handler = std::move(receiver);
        boost::asio::get_associated_cancellation_slot(handler).clear();
        boost::asio::post(executor,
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
                boost::asio::get_associated_cancellation_slot(receiver).clear();
                binding.accept = { };
            }
        });
    auto value = co_await boost::asio::async_initiate<decltype(boost::cobalt::use_op),
                                                      void(boost::system::error_code, std::optional<T>)>(
        [&](auto handler)
        {
            receiver = std::move(handler);
            binding.accept = [&](T value)
            {
                complete({ }, std::move(value));
                return true;
            };
            auto slot = boost::asio::get_associated_cancellation_slot(receiver);
            if (slot.is_connected())
            {
                slot.assign(
                    [&](boost::asio::cancellation_type type)
                    {
                        if (type != boost::asio::cancellation_type::none)
                        {
                            complete(boost::asio::error::operation_aborted);
                        }
                    });
            }
        },
        boost::cobalt::use_op);
    assert(value);
    co_return std::move(*value);
}
