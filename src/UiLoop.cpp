#include "UiLoop.h"
#include "UiInput.h"

#include <algorithm>
#include <boost/asio/executor_work_guard.hpp>
#include <boost/asio/steady_timer.hpp>
#include <boost/cobalt/op.hpp>
#include <boost/cobalt/race.hpp>
#include <boost/cobalt/this_coro.hpp>
#include <cassert>

UiLoop* UiLoop::active_{ };

struct UiLoop::FrameWait
{
    UiInput<bool> ready;
};

UiLoop::UiLoop(std::function<void()> frame, std::chrono::steady_clock::duration interval) :
    frame_(std::move(frame)),
    interval_(interval)
{
    assert(interval_ > std::chrono::steady_clock::duration::zero());
}

UiLoop& UiLoop::current()
{
    assert(active_);
    return *active_;
}

void UiLoop::start(UiTask<void> task)
{
    assert(!active_ && "UI event loops cannot nest; use co_await");
    active_ = this;
    context_.restart();
    nextFrame_ = std::chrono::steady_clock::now();
    running_.emplace(supervise(std::move(task), boost::asio::executor_arg, executor()));
}

bool UiLoop::iterate()
{
    assert(active_ == this && running_);
    context_.poll();
    if (!running_->ready())
    {
        frameRequested_.offer(true);
        context_.poll();
    }
    return collectResult();
}

void UiLoop::finish()
{
    if (running_)
    {
        context_.run();
        assert(running_->ready());
        collectResult();
    }
}

bool UiLoop::collectResult()
{
    if (!running_->ready())
    {
        return true;
    }
    auto completed = std::move(*running_);
    running_.reset();
    active_ = nullptr;
    completed.get();
    return false;
}

boost::cobalt::promise<void> UiLoop::supervise(UiTask<void> task, boost::asio::executor_arg_t, boost::asio::any_io_executor)
{
    auto work = boost::asio::make_work_guard(context_);
    // 等 SDL_AppInit 返回並啟動平台迴圈後，才執行介面流程。
    co_await boost::asio::post(boost::cobalt::use_op);
    co_await boost::cobalt::left_race(std::move(task), pump());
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
    co_await wait.ready.wait();
}

UiTask<void> UiLoop::delay(std::chrono::steady_clock::duration duration)
{
    boost::asio::steady_timer timer(co_await boost::cobalt::this_coro::executor);
    timer.expires_after(std::max(duration, std::chrono::steady_clock::duration::zero()));
    co_await timer.async_wait(boost::cobalt::use_op);
}

UiTask<void> UiLoop::pump()
{
    for (;;)
    {
        co_await frameRequested_.wait();
        frame_();
        const auto now = std::chrono::steady_clock::now();
        if (now >= nextFrame_)
        {
            // 繪製跟隨 SDL；遊戲動畫維持原有節拍，不隨螢幕更新率加速。
            nextFrame_ += interval_;
            if (nextFrame_ <= now)
            {
                nextFrame_ = now + interval_;
            }
            auto ready = std::move(frames_);
            frames_.clear();
            for (const auto& entry : ready)
            {
                entry->ready.offer(true);
            }
        }
    }
}
