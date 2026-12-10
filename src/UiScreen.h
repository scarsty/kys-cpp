#ifndef KYS_SRC_UI_SCREEN_H
#define KYS_SRC_UI_SCREEN_H

#include "Widget.h"
#include <boost/cobalt/channel.hpp>

// Standard screens describe only content and actions; the framework handles results and raw device input boundaries.
template <class Result, class Content = Widget>
class UiScreen : public Content
{
public:
    using Decision = Result;

    template <class... Args>
    explicit UiScreen(Args&&... args) : Content(std::forward<Args>(args)...)
    {
        this->setBackgroundPolicy(UiBackground::SceneOnly);
    }

    [[nodiscard]] UiTask<void> complete(Result result)
    {
        assert(completion_);
        co_await completion_->write(std::move(result));
    }

    UiAction resultAction(Result result)
    {
        return [this, result = std::move(result)]
        {
            return complete(result);
        };
    }

protected:
    bool completeFromInput(Result result)
    {
        return this->activate(resultAction(std::move(result)));
    }

private:
    friend class UiFlow;
    boost::cobalt::channel<Result>* completion_{ };
};

#endif // KYS_SRC_UI_SCREEN_H
