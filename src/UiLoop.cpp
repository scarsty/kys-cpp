#include "UiLoop.h"
#include "UiWait.h"

#include <SDL3/SDL_timer.h>
#include <algorithm>
#include <asio/steady_timer.hpp>
#include <asio/this_coro.hpp>
#include <asio/use_awaitable.hpp>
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
    frame_(std::move(frame)), poll_(std::move(poll)), interval_(interval)
{
    assert(interval_ > std::chrono::steady_clock::duration::zero());
}

UiLoop& UiLoop::current()
{
    assert(active_);
    return *active_;
}

UiTask<void> UiLoop::nextFrame()
{
    const auto executor = co_await asio::this_coro::executor;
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
    asio::steady_timer timer(co_await asio::this_coro::executor);
    timer.expires_after(std::max(duration, std::chrono::steady_clock::duration::zero()));
    co_await timer.async_wait(asio::use_awaitable);
    const auto cancellation = co_await asio::this_coro::cancellation_state;
    if (cancellation.cancelled() != asio::cancellation_type::none)
    {
        throw asio::system_error(asio::error::operation_aborted);
    }
}

void UiLoop::cancel()
{
    cancellation_.emit(asio::cancellation_type::all);
}

void UiLoop::pump(const bool& done)
{
    for (int count = 0; count < 64 && !done && context_.poll_one(); ++count)
    {
    }
    if (done)
    {
        return;
    }
    if (poll_)
    {
        poll_();
    }
    const auto now = std::chrono::steady_clock::now();
    if (now >= nextFrame_)
    {
        nextFrame_ = now + interval_;
        frame_();
        auto ready = std::move(frames_);
        frames_.clear();
        for (const auto& entry : ready)
        {
            entry->ready.publish(true);
        }
    }
#ifdef __EMSCRIPTEN__
    emscripten_sleep(1);
#else
    SDL_Delay(1);
#endif
}
