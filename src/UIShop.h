#pragma once
#include "Types.h"
#include "Menu.h"
#include "Button.h"

class UIShop : public Menu
{
    int quantityRepeats_{};

  public:
    UIShop();
    ~UIShop();

    void setShopID(int id);

    Shop* shop_ = nullptr;

    std::vector<int> plan_buy_;
    std::vector<std::shared_ptr<Button>> buttons_;

    std::shared_ptr<Button> button_ok_, button_cancel_, button_clear_;

    virtual void draw() override;
    bool onNavigate(UiNavigation navigation) override;
    virtual bool onConfirm() override;
    int calNeedMoney();

    bool onCancel() override
    {
        return decisions().publish(-1) == UiPublishResult::Accepted;
    }
};
