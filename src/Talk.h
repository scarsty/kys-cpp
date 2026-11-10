#pragma once
#include "UiFlow.h"
#include "Widget.h"
#include <string>
#include <vector>

class Talk : public Widget
{
public:
    using Decision = int;

    UiOutput<Decision>& decisions()
    {
        return decisions_;
    }

    [[nodiscard]] UiTask<int> run(UiFlow& ui);

    void onPresentation() override;

    Talk() { }

    Talk(std::string c, int h = -1) : Talk()
    {
        setContent(c);
        setHeadID(h);
    }

    virtual ~Talk() { }

    virtual void draw() override;

    PointerActivationScope pointerActivationScope() const override { return PointerActivationScope::Anywhere; }

    //virtual void onEvent(BP_Event& e) override;
    virtual bool onConfirm() override;

    void setContent(std::string c) { content_ = c; }

    void setHeadID(int h) { head_id_ = h; }

    void setHeadStyle(int s) { head_style_ = s; }

    bool onCancel() override
    {
        return decisions().publish(-1) == UiPublishResult::Accepted;
    }

protected:
    UiOutput<Decision> decisions_;

private:
    std::string content_;
    int head_id_ = -1;
    int head_style_ = 0;
    int current_line_ = 0;
    int width_ = 40;
    const int height_ = 4;    //每页行数
    std::vector<std::string> content_lines_;
};
