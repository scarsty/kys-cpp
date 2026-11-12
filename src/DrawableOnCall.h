#pragma once
#include "Widget.h"
#include <functional>

// 只接受繪圖函數；互動與流程由呼叫端的協程處理。
class DrawableOnCall : public Widget
{
public:
    DrawableOnCall(std::function<void()> draw);
    virtual ~DrawableOnCall() = default;

    void draw() override;

private:
    std::function<void()> draw_;
};
