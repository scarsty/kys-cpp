#pragma once
#include "Menu.h"
#include "UiFlow.h"
#include "Widget.h"

class UISystem : public Widget
{
public:
    using Decision = int;

    UiOutput<Decision>& decisions()
    {
        return decisions_;
    }

    void onPresentation() override
    {
        result_ = -1;
    }

    int getResult() const
    {
        return result_;
    }

    void completeWithResult(int value)
    {
        result_ = value;
        decisions_.publish(result_);
    }

    [[nodiscard]] UiTask<void> selectAction(UiFlow ui, int selection);

    UISystem();
    ~UISystem();

    std::shared_ptr<MenuText> title_;

    [[nodiscard]] static UiTask<int> askExit(UiFlow& ui, int mode = 0);

protected:
    UiOutput<Decision> decisions_;
    int result_ = -1;

};
