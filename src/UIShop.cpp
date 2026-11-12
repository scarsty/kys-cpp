#include "UIShop.h"
#include "Event.h"
#include "Font.h"
#include "Save.h"
#include "strfunc.h"

UIShop::UIShop()
{
    plan_buy_.resize(SHOP_ITEM_COUNT, 0);
    for (int i = 0; i < SHOP_ITEM_COUNT; i++)
    {
        auto* text = addChild<Button>();
        text->setFontSize(24);
        text->setPosition(bounds().x + (0), bounds().y + (30 + 25 * i));

        auto* button_left = text->addChild<Button>();
        button_left->setPosition(text->bounds().x + (36 * 12 + 36), text->bounds().y + (5));
        button_left->setTexture("title", 104);
        buttons_.push_back(button_left);

        auto* button_right = text->addChild<Button>();
        button_right->setPosition(text->bounds().x + (36 * 12 + 108), text->bounds().y + (5));
        button_right->setTexture("title", 105);
        buttons_.push_back(button_right);
    }
    button_ok_ = addChild<Button>();
    button_ok_->setText("確認");
    button_ok_->setPosition(bounds().x + (0), bounds().y + (190));
    button_cancel_ = addChild<Button>();
    button_cancel_->setText("取消");
    button_cancel_->setPosition(bounds().x + (100), bounds().y + (190));
    button_clear_ = addChild<Button>();
    button_clear_->setText("清除");
    button_clear_->setPosition(bounds().x + (200), bounds().y + (190));

    setPosition(200, 230);

    //的前面几个是物品项，后面3个是按钮
}

UIShop::~UIShop()
{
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
    if (navigation.dx() && active_child_ >= 0 && active_child_ < SHOP_ITEM_COUNT)
    {
        if (!navigation.repeated)
            quantityRepeats_ = 0;
        if (quantityRepeats_ == 0 || quantityRepeats_ > 5)
            plan_buy_[active_child_] =
                std::clamp(plan_buy_[active_child_] + navigation.dx(), 0, int(shop_->Total[active_child_]));
        ++quantityRepeats_;
        return true;
    }
    return Menu::onNavigate(navigation);
}

bool UIShop::onConfirm()
{
    const auto* selected = focusedChild();
    for (int i = 0; i < SHOP_ITEM_COUNT * 2; i++)
    {
        if (selected == buttons_[i]->parent() && selected->getActiveChildIndex() == buttons_[i]->getTag())
        {
            int index = i / 2;
            int lr = i % 2;
            if (lr == 0)
            {
                if (plan_buy_[index] > 0)
                {
                    plan_buy_[index]--;
                }
            }
            else
            {
                if (plan_buy_[index] < shop_->Total[index])
                {
                    plan_buy_[index]++;
                }
            }
        }
    }
    if (selected == button_ok_)
    {
        if (calNeedMoney() <= Save::getInstance()->getMoneyCountInBag())
        {
            result_ = 0;
            completeFromInput(result_);
        }
    }
    if (selected == button_cancel_)
    {
        result_ = -1;
        completeFromInput(result_);
    }
    if (selected == button_clear_)
    {
        for (int i = 0; i < SHOP_ITEM_COUNT; i++)
        {
            plan_buy_[i] = 0;
        }
    }
    return true;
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
