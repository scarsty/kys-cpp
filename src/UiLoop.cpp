#include "UiLoop.h"

#include <asio/redirect_error.hpp>
#include <asio/steady_timer.hpp>
#include <asio/this_coro.hpp>
#include <asio/use_awaitable.hpp>
#include <SDL3/SDL_timer.h>
#include <algorithm>
#include <cassert>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

UiLoop* UiLoop::active_{ };

struct UiLoop::FrameWait
{
    explicit FrameWait(asio::any_io_executor executor) : timer(executor)
    {
    }
    asio::steady_timer timer;
};

UiLoop::UiLoop(std::function<void()> frame, std::function<void()> poll,
               std::chrono::steady_clock::duration interval) : frame_(std::move(frame)),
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

UiTask<void> UiLoop::nextFrame()
{
    const auto executor = co_await asio::this_coro::executor;
    assert(active_ == this && &executor.context() == &context_);
    auto wait = std::make_shared<FrameWait>(executor);
    wait->timer.expires_at(std::chrono::steady_clock::time_point::max());
    std::erase_if(frames_, [](const auto& entry)
                  {
                      return entry.expired();
                  });
    frames_.push_back(wait);
    asio::error_code error;
    co_await wait->timer.async_wait(asio::redirect_error(asio::use_awaitable, error));
    const auto cancellation = co_await asio::this_coro::cancellation_state;
    if (cancellation.cancelled() != asio::cancellation_type::none)
    {
        throw asio::system_error(asio::error::operation_aborted);
    }
    if (error && error != asio::error::operation_aborted)
    {
        throw asio::system_error(error);
    }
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
            if (const auto wait = entry.lock())
            {
                wait->timer.cancel();
            }
        }
    }
#ifdef __EMSCRIPTEN__
    emscripten_sleep(1);
#else
    SDL_Delay(1);
#endif
}
