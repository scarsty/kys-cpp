#ifndef KYS_SRC_TALK_H
#define KYS_SRC_TALK_H

#include "UiRegion.h"
#include "UiScreen.h"
#include "Widget.h"
#include <string>
#include <vector>

class Talk : public UiScreen<int>
{
public:
    Talk()
    {
        setBackgroundPolicy(UiBackground::PreviousScreen);
        onOpen([this]
            {
                prepareText();
            });
        addChild<UiCanvasRegion>();
        onClick([this]
            {
                return advancePage();
            });
        onBack(resultAction(-1));
    }

    Talk(std::string c, int h = -1) : Talk()
    {
        setContent(c);
        setHeadID(h);
    }

    void setContent(std::string c) { content_ = c; }

    void setHeadID(int h) { head_id_ = h; }

private:
    void draw() override;
    void prepareText();
    UiTask<void> advancePage();
    std::string content_;
    int head_id_ = -1;
    int current_line_ = 0;
    const int height_ = 4;    // Lines per page
    std::vector<std::string> content_lines_;
};

#endif // KYS_SRC_TALK_H
