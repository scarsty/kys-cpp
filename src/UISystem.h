#pragma once
#include "RunNode.h"
#include "Menu.h"

class UISystem : public RunNode
{
public:
    UISystem();
    ~UISystem();

    std::shared_ptr<MenuText> title_;

    virtual void onConfirm(UiActions& actions, UiFlow& ui) override;
    UiTask<void> confirmSelection(UiFlow& ui);
    virtual void onPressedCancel() override { exitWithResult(-1); }

    static UiTask<int> askExit(UiFlow& ui, bool windowClose = false);
};

