#pragma once
#include "TextBox.h"
#include "UiFlow.h"

class Menu : public TextBox
{
public:
    bool onNavigate(UiNavigation navigation) override;
    UiNavigationKeys navigationKeys() const override
    {
        return UiNavigationKeys::ArrowsAndWasd;
    }

    PointerResult onPointerEvent(const PointerEvent&) override
    {
        return PointerResult::Ignored;
    }

    void arrange(int x, int y, int inc_x, int inc_y);
    void onPresentation() override;

    void setStartItem(int index) { focusChild(index); }
};

class MenuList : public Menu
{
public:
    MenuList() = default;
    MenuList(std::vector<std::string> items);
    void setStrings(std::vector<std::string> items, std::vector<Color> colors = { },
        std::vector<Color> outlineColors = { }, std::vector<bool> animateOutlines = { },
        std::vector<int> outlineThicknesses = { });
    void setFlatStyle(int width, int rowHeight);

private:
    std::optional<SDL_Point> flat_size_;
};

// 選單內容可以嵌入畫面；只有獨立的選擇對話框持有完成結果。
template <class Content = Menu>
class MenuDialog : public UiScreen<int, Content>
{
public:
    using UiScreen<int, Content>::UiScreen;

    UiBackground backgroundPolicy() const override { return UiBackground::PreviousScreen; }

    UiTask<int> run(UiFlow& ui) { return ui.choose(*this); }

    bool onConfirm() override
    {
        const auto index = this->focusedIndex();
        return index >= 0 && this->getChild(index)->getVisible() && this->getChild(index)->enabled()
            && this->completeFromInput(index);
    }

    bool onCancel() override { return this->completeFromInput(-1); }
};

class MenuText : public MenuDialog<MenuList>
{
public:
    using MenuDialog<MenuList>::MenuDialog;
};
