#pragma once
#include "RunNode.h"
#include "Menu.h"

class UISystem : public RunNode
{
public:
    UISystem();
    ~UISystem();

    std::shared_ptr<MenuText> title_;

    virtual UiTask<void> onPressedOK() override;
    virtual void onPressedCancel() override { exitWithResult(-1); }

    static UiTask<int> askExit(int mode = 0);
};

