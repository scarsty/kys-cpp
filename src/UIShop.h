#pragma once
#include "Button.h"
#include "Menu.h"
#include "Types.h"

class UIShop : public UiScreen<int, UiFocusGroup>
{
    int quantityRepeats_{ };

public:
    UIShop();

    void setShopID(int id);

    Shop* shop_ = nullptr;

    std::vector<int> plan_buy_;
    virtual void draw() override;
    bool onNavigate(UiNavigation navigation) override;
    int calNeedMoney();

private:
    void changeQuantity(int index, int delta);
};
