#pragma once

#include "UiInput.h"
#include "UiTask.h"

#include <boost/asio/io_context.hpp>
#include <boost/cobalt/promise.hpp>
#include <chrono>
#include <optional>

// 所有介面流程共用主執行緒；只有應用程式入口可以啟動事件迴圈。
class UiLoop
{
public:
    static constexpr auto AnimationInterval = std::chrono::nanoseconds(16'666'666);

    UiLoop() = default;
    UiLoop(const UiLoop&) = delete;
    UiLoop& operator=(const UiLoop&) = delete;

    static UiLoop& current();
    [[nodiscard]] UiTask<void> nextAnimationTick();
    [[nodiscard]] UiTask<void> nextDisplayFrame();
    [[nodiscard]] UiTask<void> delay(std::chrono::steady_clock::duration duration);

    boost::asio::any_io_executor executor()
    {
        return context_.get_executor();
    }

    void start(UiTask<void> task);
    std::uint64_t animationFrame() const { return animationFrame_; }
    bool poll();
    bool iterate(std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now());
    void finish();

private:
    static UiLoop* active_;
    boost::asio::io_context context_{ 1 };
    UiSignal animationTick_;
    std::uint64_t animationFrame_{};
    UiSignal displayFrame_;
    std::chrono::steady_clock::time_point nextAnimationTick_;
    UiInput<std::chrono::steady_clock::time_point> frameRequested_;
    std::optional<boost::cobalt::promise<void>> running_;

    boost::cobalt::promise<void> supervise(UiTask<void> task, boost::asio::executor_arg_t, boost::asio::any_io_executor);
    bool collectResult();

    UiTask<void> pump();
};
