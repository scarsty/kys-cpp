#pragma once
#include "Button.h"
#include "Menu.h"
#include "Types.h"
#include <array>

class UIShop : public UiScreen<int, UiFocusGroup>
{
public:
    explicit UIShop(const Shop& shop);

    const std::array<int, SHOP_ITEM_COUNT>& purchases() const { return plan_buy_; }

    int totalPrice() const;

private:
    const Shop& shop_;
    std::array<int, SHOP_ITEM_COUNT> plan_buy_{ };
    int quantityRepeats_{ };

    void draw() override;
    bool onNavigate(UiNavigation navigation) override;
    void changeQuantity(int index, int delta);
};
