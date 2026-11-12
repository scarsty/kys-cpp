#pragma once
#include "TextBox.h"
#include "UiControls.h"
#include "UiFlow.h"

class MenuList : public TextBox
{
public:
    MenuList() { setFocusNavigation(UiFocusDirection::Spatial); }

    void arrange(int x, int y, int inc_x, int inc_y);
    void setStrings(std::vector<std::string> items, std::vector<Color> colors = { },
        std::vector<Color> outlineColors = { }, std::vector<bool> animateOutlines = { },
        std::vector<int> outlineThicknesses = { });
    void setFlatStyle(int width, int rowHeight);

private:
    std::optional<SDL_Point> flat_size_;
};

// 選單內容可以嵌入畫面；只有獨立的選擇對話框持有完成結果。
template <class Content = UiFocusGroup>
class MenuDialog : public UiScreen<int, Content>
{
public:
    MenuDialog()
    {
        this->setBackgroundPolicy(UiBackground::PreviousScreen);
        this->onClick(*this, [this](UiFlow)
            {
                return chooseFocusedItem();
            });
        this->onDismiss([this](UiFlow)
            {
                return this->complete(-1);
            });
    }

    UiTask<int> run(UiFlow& ui) { return ui.choose(*this); }

private:
    UiTask<void> chooseFocusedItem()
    {
        const auto index = this->focusedIndex();
        if (index >= 0 && this->getChild(index)->getVisible() && this->getChild(index)->enabled())
        {
            co_await this->complete(index);
        }
    }
};

using MenuText = MenuDialog<MenuList>;
