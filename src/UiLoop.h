#pragma once

#include "UiTask.h"

#include <asio/bind_cancellation_slot.hpp>
#include <asio/cancellation_signal.hpp>
#include <asio/co_spawn.hpp>
#include <asio/io_context.hpp>
#include <asio/executor_work_guard.hpp>
#include <chrono>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <vector>

// 所有介面流程共用主執行緒；只有應用程式入口可以啟動事件迴圈。
class UiLoop
{
public:
    explicit UiLoop(std::function<void()> frame, std::function<void()> poll = { },
                    std::chrono::steady_clock::duration interval = std::chrono::milliseconds(16));
    UiLoop(const UiLoop&) = delete;
    UiLoop& operator=(const UiLoop&) = delete;

    static UiLoop& current();
    [[nodiscard]] UiTask<void> nextFrame();
    [[nodiscard]] UiTask<void> delay(std::chrono::steady_clock::duration duration);
    void cancel();
    asio::any_io_executor executor()
    {
        return context_.get_executor();
    }

    template <class T>
    T run(UiTask<T> task)
    {
        if (active_)
        {
            throw std::logic_error("UI event loops cannot nest; use co_await");
        }
        active_ = this;
        UiScopeExit reset([this]
                          {
                              active_ = nullptr;
                          });
        context_.restart();
        const auto work = asio::make_work_guard(context_);
        nextFrame_ = std::chrono::steady_clock::now();
        bool done{ };
        std::exception_ptr error;
        std::optional<std::conditional_t<std::is_void_v<T>, bool, T>> result;
        if constexpr (std::is_void_v<T>)
        {
            asio::co_spawn(context_, std::move(task),
                           asio::bind_cancellation_slot(cancellation_.slot(),
                                                        [&](std::exception_ptr failure)
                                                        {
                                                            error = failure;
                                                            done = true;
                                                        }));
        }
        else
        {
            asio::co_spawn(context_, std::move(task),
                           asio::bind_cancellation_slot(cancellation_.slot(),
                                                        [&](std::exception_ptr failure, T value)
                                                        {
                                                            error = failure;
                                                            if (!failure)
                                                            {
                                                                result.emplace(std::move(value));
                                                            }
                                                            done = true;
                                                        }));
        }
        try
        {
            while (!done)
            {
                pump(done);
            }
        } catch (...)
        {
            const auto failure = std::current_exception();
            cancel();
            context_.restart();
            while (!done)
            {
                context_.run_one();
            }
            std::rethrow_exception(failure);
        }
        if (error)
        {
            std::rethrow_exception(error);
        }
        if constexpr (!std::is_void_v<T>)
        {
            return std::move(*result);
        }
    }

private:
    struct FrameWait;
    static UiLoop* active_;
    asio::io_context context_{ 1 };
    asio::cancellation_signal cancellation_;
    std::vector<std::weak_ptr<FrameWait>> frames_;
    std::function<void()> frame_;
    std::function<void()> poll_;
    std::chrono::steady_clock::duration interval_;
    std::chrono::steady_clock::time_point nextFrame_{ };

    void pump(const bool& done);
};
