#include "UiLoop.h"
#include "UiWait.h"

#include <algorithm>
#include <boost/asio/steady_timer.hpp>
#include <boost/cobalt/op.hpp>
#include <boost/cobalt/race.hpp>
#include <boost/cobalt/this_coro.hpp>
#include <cassert>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

UiLoop* UiLoop::active_{ };

struct UiLoop::FrameWait
{
    UiOutput<bool> ready;
};

UiLoop::UiLoop(std::function<void()> frame, std::function<void()> poll, std::chrono::steady_clock::duration interval) :
    frame_(std::move(frame)),
    poll_(std::move(poll)),
    interval_(interval)
{
    assert(interval_ > std::chrono::steady_clock::duration::zero());
}

UiLoop& UiLoop::current()
{
    assert(active_);
    return *active_;
}

boost::cobalt::promise<void> UiLoop::start(UiTask<void> task, boost::asio::executor_arg_t, boost::asio::any_io_executor)
{
    co_await boost::cobalt::left_race(std::move(task), pump());
}

void UiLoop::run(UiTask<void> task)
{
    assert(!active_ && "UI event loops cannot nest; use co_await");
    active_ = this;
    UiScopeExit reset(
        []
        {
            active_ = nullptr;
        });
    context_.restart();
    auto running = start(std::move(task), boost::asio::executor_arg, executor());
#ifdef __EMSCRIPTEN__
    while (!running.ready())
    {
        context_.poll();
        emscripten_sleep(1);
    }
#else
    context_.run();
#endif
    running.get();
}

UiTask<void> UiLoop::nextFrame()
{
    const auto executor = co_await boost::cobalt::this_coro::executor;
    assert(active_ == this && &executor.context() == &context_);
    FrameWait wait;
    frames_.push_back(&wait);
    UiScopeExit unregister(
        [&]
        {
            std::erase(frames_, &wait);
        });
    co_await uiAwaitOutput(wait.ready);
}

UiTask<void> UiLoop::delay(std::chrono::steady_clock::duration duration)
{
    boost::asio::steady_timer timer(co_await boost::cobalt::this_coro::executor);
    timer.expires_after(std::max(duration, std::chrono::steady_clock::duration::zero()));
    co_await timer.async_wait(boost::cobalt::use_op);
}

UiTask<void> UiLoop::pump()
{
    boost::asio::steady_timer timer(co_await boost::cobalt::this_coro::executor);
    auto nextFrame = std::chrono::steady_clock::now();
    for (;;)
    {
        if (poll_)
        {
            poll_();
        }
        const auto now = std::chrono::steady_clock::now();
        if (now >= nextFrame)
        {
            nextFrame = now + interval_;
            frame_();
            auto ready = std::move(frames_);
            frames_.clear();
            for (const auto& entry : ready)
            {
                entry->ready.publish(true);
            }
        }
        timer.expires_after(std::chrono::milliseconds(1));
        co_await timer.async_wait(boost::cobalt::use_op);
    }
}
