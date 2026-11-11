#pragma once

#include "UiOutput.h"
#include "Widget.h"

// 一般畫面只描述內容與操作；結果及原始裝置輸入的邊界由框架提供。
template <class Result> class UiScreen : public Widget
{
  public:
    using Decision = Result;

    UiBackground backgroundPolicy() const override
    {
        return UiBackground::SceneOnly;
    }
    UiOutput<Result> &decisions()
    {
        return decisions_;
    }
    UiPublishResult complete(Result result)
    {
        return decisions_.publish(std::move(result));
    }

  private:
    UiOutput<Result> decisions_;
    void onEvent(EngineEvent &) final {}
    PointerResult onPointerEvent(const PointerEvent &) final
    {
        return PointerResult::Ignored;
    }
    void onTouchSample(const TouchSample &) final {}
};
