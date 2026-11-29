#pragma once

#include <coroutine>

#include <boost/cobalt/noop.hpp>
#include <boost/cobalt/task.hpp>
#include <utility>

template <class T = void>
using UiTask = boost::cobalt::task<T>;

template <class Cleanup>
class UiScopeExit
{
public:
    explicit UiScopeExit(Cleanup cleanup) : cleanup_(std::move(cleanup))
    {
    }

    ~UiScopeExit()
    {
        cleanup_();
    }

    UiScopeExit(const UiScopeExit&) = delete;
    UiScopeExit& operator=(const UiScopeExit&) = delete;

private:
    Cleanup cleanup_;
};
