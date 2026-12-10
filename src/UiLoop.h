#ifndef KYS_SRC_UI_LOOP_H
#define KYS_SRC_UI_LOOP_H

#include "UiInput.h"
#include "UiTask.h"

#include <boost/asio/io_context.hpp>
#include <boost/cobalt/promise.hpp>
#include <chrono>
#include <functional>
#include <optional>

// All UI flows share the main thread; only the application entry point may drive the event loop.
class UiLoop
{
public:
    static constexpr auto AnimationInterval = std::chrono::nanoseconds(16'666'666);

    explicit UiLoop(std::function<void()> frame,
        std::chrono::steady_clock::duration animationInterval = AnimationInterval);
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
    bool iterate();
    void finish();

private:
    static UiLoop* active_;
    boost::asio::io_context context_{ 1 };
    UiSignal animationTick_;
    UiSignal displayFrame_;
    std::function<void()> frame_;
    std::chrono::steady_clock::duration animationInterval_;
    std::chrono::steady_clock::time_point nextAnimationTick_;
    UiInput<bool> frameRequested_;
    std::optional<boost::cobalt::promise<void>> running_;

    boost::cobalt::promise<void> supervise(UiTask<void> task, boost::asio::executor_arg_t, boost::asio::any_io_executor);
    bool collectResult();

    UiTask<void> pump();
};

#endif // KYS_SRC_UI_LOOP_H
