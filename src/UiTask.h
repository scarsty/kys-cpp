#pragma once

#include <asio/awaitable.hpp>
#include <utility>

template <class T = void>
using UiTask = asio::awaitable<T>;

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

class UiFlow;
