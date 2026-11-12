#include "UIShop.h"
#include "Event.h"
#include "Font.h"
#include "Save.h"
#include "strfunc.h"

UIShop::UIShop()
{
    setBackgroundPolicy(UiBackground::PreviousScreen);
    plan_buy_.resize(SHOP_ITEM_COUNT, 0);
    for (int i = 0; i < SHOP_ITEM_COUNT; i++)
    {
        auto* text = addChild<Button>();
        text->setFontSize(24);
        text->setPosition(bounds().x + (0), bounds().y + (30 + 25 * i));

        for (int delta : { -1, 1 })
        {
            auto* button = text->addChild<Button>();
            button->setPosition(text->bounds().x + 36 * 12 + (delta < 0 ? 36 : 108), text->bounds().y + 5);
            button->setTexture("title", delta < 0 ? 104 : 105);
            onClick(*button, ui::co_invoke([this, i, delta](UiFlow) -> UiTask<void>
                                 {
                                     changeQuantity(i, delta);
                                     co_return;
                                 }));
        }
    }
    auto* confirm = addChild<Button>();
    confirm->setText("確認");
    confirm->setPosition(x_, y_ + 190);
    onClick(*confirm, ui::co_invoke([this](UiFlow) -> UiTask<void>
                          {
                              if (calNeedMoney() <= Save::getInstance()->getMoneyCountInBag())
                              {
                                  co_await complete(0);
                              }
                          }));
    auto* cancel = addChild<Button>();
    cancel->setText("取消");
    cancel->setPosition(x_ + 100, y_ + 190);
    auto close = [this](UiFlow)
    {
        return complete(-1);
    };
    onClick(*cancel, close);
    onDismiss(std::move(close));
    auto* clear = addChild<Button>();
    clear->setText("清除");
    clear->setPosition(x_ + 200, y_ + 190);
    onClick(*clear, ui::co_invoke([this](UiFlow) -> UiTask<void>
                        {
                            std::ranges::fill(plan_buy_, 0);
                            co_return;
                        }));

    setPosition(200, 230);

    //的前面几个是物品项，后面3个是按钮
}

void UIShop::setShopID(int id)
{
    shop_ = Save::getInstance()->getShop(id);
}

void UIShop::draw()
{
    Engine::getInstance()->fillColor({ 0, 0, 0, 128 }, 0, 0, -1, -1);
    int x = x_, y = y_;

    std::string str;
    auto font = Font::getInstance();

    str = "品名             價格    存貨    持有    計劃";
    font->draw(str, 24, x, y, { 200, 150, 50, 255 });

    for (int i = 0; i < 5; i++)
    {
        auto item = Save::getInstance()->getItem(shop_->ItemID[i]);
        int count = Save::getInstance()->getItemCountInBag(item->ID);
        str = std::string(item->Name) + std::string(abs(12 - Font::getTextDrawSize(item->Name)), ' ');
        str += std::format("{:8}{:8}{:8}{:8}", shop_->Price[i], shop_->Total[i], count, plan_buy_[i]);
        // str = std::format("{:12}{:8}{:8}{:8}{:8}", item->Name, shop_->Price[i], shop_->Total[i], count,
        // plan_buy_[i]);
        static_cast<Button*>(getChild(i))->setText(str);
    }

    int need_money = calNeedMoney();
    str = std::format("總計銀兩{:8}", need_money);
    font->draw(str, 24, 300 + x, y + 25 + 6 * 25, { 255, 255, 255, 255 });

    Color c = { 255, 255, 255, 255 };
    int money = Save::getInstance()->getMoneyCountInBag();
    str = std::format("持有銀兩{:8}", money);
    if (money < need_money)
    {
        c = { 250, 50, 50, 255 };
    }
    font->draw(str, 24, 300 + x, y + 25 + 7 * 25, c);
}

bool UIShop::onNavigate(UiNavigation navigation)
{
    const auto row = focusedIndex();
    if (navigation.dx() && row >= 0 && row < SHOP_ITEM_COUNT)
    {
        if (!navigation.repeated)
            quantityRepeats_ = 0;
        if (quantityRepeats_ == 0 || quantityRepeats_ > 5)
            changeQuantity(row, navigation.dx());
        ++quantityRepeats_;
        return true;
    }
    return Widget::onNavigate(navigation);
}

void UIShop::changeQuantity(int index, int delta)
{
    plan_buy_[index] = std::clamp(plan_buy_[index] + delta, 0, int(shop_->Total[index]));
}

int UIShop::calNeedMoney()
{
    int need_money = 0;
    for (int i = 0; i < SHOP_ITEM_COUNT; i++)
    {
        need_money += plan_buy_[i] * shop_->Price[i];
    }
    return need_money;
}
