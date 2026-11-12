#pragma once
#include "TextBox.h"
#include "UiFlow.h"
#include <map>

class Menu : public TextBox
{
public:
    [[nodiscard]] UiTask<int> run(UiFlow& ui);

    int getResult() const
    {
        return result_;
    }

    void setResult(int value)
    {
        result_ = value;
    }

    UiTask<void> completeWithResult(int value)
    {
        result_ = value;
        co_await complete(value);
    }

    Menu();
    virtual ~Menu();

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
    virtual bool onConfirm() override;
    virtual bool onCancel() override;

    void onPresentation() override;
    void checkActiveToResult();

    void setStartItem(int s) { start_ = s; }

    void setLRStyle(int i) { lr_style_ = i; }

    void setUDStyle(int i) { ud_style_ = i; }

protected:
    int result_ = -1;

    int start_ = 0;
    int lr_style_ = 0;    //左右切换的方式，十字键或肩键
    int ud_style_ = 0;    //上下切换的方式，若为1，只接受翻页键
};

class MenuText : public Menu
{
public:
    MenuText() { }

    virtual ~MenuText() { }

    MenuText(std::vector<std::string> items);
    void setStrings(std::vector<std::string> items, std::vector<Color> colors = { },
        std::vector<Color> outlineColors = { }, std::vector<bool> animateOutlines = { },
        std::vector<int> outlineThicknesses = { });
    //void draw() override;

    std::vector<std::string> strings_;
    std::map<std::string, Widget*> childs_text_;
    std::string getStringFromResult(int i);

    std::string getResultString() { return getStringFromResult(result_); }

    int getResultFromString(std::string str);
    void setFlatStyle(int width, int rowHeight);

private:
    std::optional<SDL_Point> flat_size_;
};
