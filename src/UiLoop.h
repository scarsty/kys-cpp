#pragma once

#include "UiTask.h"

#include <boost/asio/io_context.hpp>
#include <boost/cobalt/promise.hpp>
#include <chrono>
#include <functional>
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

    boost::asio::any_io_executor executor()
    {
        return context_.get_executor();
    }

    void run(UiTask<void> task);

private:
    struct FrameWait;
    static UiLoop* active_;
    boost::asio::io_context context_{ 1 };
    std::vector<FrameWait*> frames_;
    std::function<void()> frame_;
    std::function<void()> poll_;
    std::chrono::steady_clock::duration interval_;

    boost::cobalt::promise<void> start(UiTask<void> task, boost::asio::executor_arg_t, boost::asio::any_io_executor);

    UiTask<void> pump();
};
