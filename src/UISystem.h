#pragma once
#include "Menu.h"
#include "UiFlow.h"
#include "UiScreen.h"
#include "Widget.h"

class UISystem : public UiScreen<int>
{
public:
    UiBackground backgroundPolicy() const override
    {
        return UiBackground::PreviousScreen;
    }

    using Decision = int;

    void onPresentation() override
    {
        result_ = -1;
    }

    int getResult() const
    {
        return result_;
    }

    UiTask<void> completeWithResult(int value)
    {
        result_ = value;
        co_await complete(result_);
    }

    [[nodiscard]] UiTask<void> selectAction(UiFlow ui, int selection);

    UISystem();
    ~UISystem();

    MenuText* title_{};

    [[nodiscard]] static UiTask<int> askExit(UiFlow& ui, int mode = 0);

protected:
    int result_ = -1;

};
