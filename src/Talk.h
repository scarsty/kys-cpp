#pragma once
#include "UiFlow.h"
#include "UiRegion.h"
#include "UiScreen.h"
#include "Widget.h"
#include <string>
#include <vector>

class Talk : public UiScreen<int>
{
public:
    using Decision = int;

    [[nodiscard]] UiTask<int> run(UiFlow& ui);

    Talk()
    {
        setBackgroundPolicy(UiBackground::PreviousScreen);
        addChild<UiCanvasRegion>();
        onClick(*this, [this](UiFlow)
            {
                return advancePage();
            });
        auto dismissAction = [this](UiFlow)
        {
            return complete(-1);
        };
        onDismiss(dismissAction);
        onContextMenu(std::move(dismissAction));
    }

    Talk(std::string c, int h = -1) : Talk()
    {
        setContent(c);
        setHeadID(h);
    }

    virtual ~Talk() { }

    virtual void draw() override;

    void setContent(std::string c) { content_ = c; }

    void setHeadID(int h) { head_id_ = h; }

    void setHeadStyle(int s) { head_style_ = s; }

private:
    void prepareText();
    UiTask<void> advancePage();
    std::string content_;
    int head_id_ = -1;
    int head_style_ = 0;
    int current_line_ = 0;
    int width_ = 40;
    const int height_ = 4;    //每页行数
    std::vector<std::string> content_lines_;
};
