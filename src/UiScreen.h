#pragma once

#include "Widget.h"
#include <boost/cobalt/channel.hpp>

// 一般畫面只描述內容與操作；結果及原始裝置輸入的邊界由框架提供。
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
