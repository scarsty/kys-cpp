#ifndef KYS_SRC_UI_TASK_H
#define KYS_SRC_UI_TASK_H

#include <coroutine>

#include <boost/cobalt/noop.hpp>
#include <boost/cobalt/task.hpp>
#include <utility>

template <class T = void>
using UiTask = boost::cobalt::task<T>;

namespace ui
{
[[nodiscard]] inline constexpr auto cancellation_point() noexcept
{
    return boost::cobalt::noop{ };
}
}    //namespace ui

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

#endif // KYS_SRC_UI_TASK_H
