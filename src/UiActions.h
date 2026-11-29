#pragma once
#include "UiInput.h"
#include <boost/cobalt/race.hpp>
#include <boost/cobalt/join.hpp>
#include <cstdint>
#include <functional>

// Keep the factory (and its captures) alive until its coroutine has joined.
class UiActions
{
public:
    template<class Action>
    void add(Action action) { jobs_.emplace_back(std::move(action)); }
    bool empty() const { return jobs_.empty(); }

    UiTask<void> run(const bool& closing)
    {
        for (auto& job : jobs_)
        {
            if (closing) break;
            co_await job();
        }
    }

private:
    std::vector<std::function<UiTask<void>()>> jobs_;
};

class UiActionScope
{
public:
    bool ready() const { return !closing_ && pending_.waiting(); }

    void close()
    {
        closing_ = true;
        closed_.offer(true);
    }

    UiTask<void> run(UiTask<void> entrance, const std::uint64_t& generation,
        UiTask<void> work = boost::cobalt::noop{})
    {
        co_await boost::cobalt::left_race(closed_.wait(),
            boost::cobalt::join(serve(std::move(entrance), generation), std::move(work)));
    }

    void dispatch(UiActions actions, std::uint64_t generation)
    {
        if (ready() && !actions.empty())
        {
            dispatched_ = generation;
            pending_.offer(std::move(actions));
        }
    }

private:
    UiTask<void> serve(UiTask<void> entrance, const std::uint64_t& generation)
    {
        co_await std::move(entrance);
        while (!closing_)
        {
            auto actions = co_await pending_.wait();
            if (generation == dispatched_) co_await actions.run(closing_);
        }
    }

    UiInput<bool> closed_;
    UiInput<UiActions> pending_;
    std::uint64_t dispatched_{};
    bool closing_{};
};
