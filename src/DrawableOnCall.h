#pragma once
#include "Widget.h"
#include <functional>

struct DrawableItemContext
{
    int itemIndex = -1;
};

// 只接受繪圖函數；互動與流程由呼叫端的協程處理。
class DrawableOnCall : public Widget
{
public:
    DrawableOnCall(std::function<void(DrawableOnCall*)> draw);
    virtual ~DrawableOnCall() = default;

    virtual void updateScreenWithContext(const DrawableItemContext& context);

    int getItemIndex() const { return context_.itemIndex; }

    void draw() override;

protected:
    DrawableItemContext context_;

private:
    std::function<void(DrawableOnCall*)> draw_;
};
