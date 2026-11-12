#pragma once

#include "Widget.h"
#include <boost/cobalt/channel.hpp>

// 一般畫面只描述內容與操作；結果及原始裝置輸入的邊界由框架提供。
template <class Result>
class UiScreen : public Widget
{
public:
    using Decision = Result;

    UiBackground backgroundPolicy() const override
    {
        return UiBackground::SceneOnly;
    }

    [[nodiscard]] UiTask<void> complete(Result result)
    {
        assert(result_);
        co_await result_->write(std::move(result));
    }

protected:
    bool completeFromInput(Result result)
    {
        if (!result_)
        {
            return false;
        }
        return activate([this, result = std::move(result)](const UiFlow&) mutable
            {
                return complete(std::move(result));
            });
    }

private:
    friend class UiFlow;
    boost::cobalt::channel<Result>* result_{ };
};
