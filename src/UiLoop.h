#pragma once

#include "UiInput.h"
#include "UiTask.h"

#include <boost/asio/io_context.hpp>
#include <boost/cobalt/promise.hpp>
#include <chrono>
#include <functional>
#include <optional>
#include <vector>

// 所有介面流程共用主執行緒；只有應用程式入口可以啟動事件迴圈。
class UiLoop
{
public:
    static constexpr auto FrameInterval = std::chrono::nanoseconds(16'666'666);

    explicit UiLoop(std::function<void()> frame,
        std::chrono::steady_clock::duration interval = FrameInterval);
    UiLoop(const UiLoop&) = delete;
    UiLoop& operator=(const UiLoop&) = delete;

    static UiLoop& current();
    [[nodiscard]] UiTask<void> nextFrame();
    [[nodiscard]] UiTask<void> delay(std::chrono::steady_clock::duration duration);

    boost::asio::any_io_executor executor()
    {
        return context_.get_executor();
    }

    void start(UiTask<void> task);
    bool iterate();
    void finish();

private:
    struct FrameWait;
    static UiLoop* active_;
    boost::asio::io_context context_{ 1 };
    std::vector<FrameWait*> frames_;
    std::function<void()> frame_;
    std::chrono::steady_clock::duration interval_;
    std::chrono::steady_clock::time_point nextFrame_;
    UiInput<bool> frameRequested_;
    std::optional<boost::cobalt::promise<void>> running_;

    boost::cobalt::promise<void> supervise(UiTask<void> task, boost::asio::executor_arg_t, boost::asio::any_io_executor);
    bool collectResult();

    UiTask<void> pump();
};
