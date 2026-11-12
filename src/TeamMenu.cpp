#include "TeamMenu.h"
#include "Button.h"
#include "Save.h"
#include "UiFlow.h"

TeamMenu::TeamMenu()
{
    int w, h;
    Engine::getInstance()->getUISize(w, h);
    for (int i = 0; i < TEAMMATE_COUNT; i++)
    {
        auto* h = addChild<Head>();
        h->setPosition(bounds().x + (i % 2 * 250), bounds().y + (i / 2 * 100));
        h->setHaveBox(false);
        //h->setOnlyHead(true);
        heads_.push_back(h);
        //selected_.push_back(0);
    }
    button_all_ = addChild<Button>();
    button_all_->setText("全選");
    button_all_->setFontSize(30);
    button_ok_ = addChild<Button>();
    button_ok_->setText("確定");
    button_ok_->setFontSize(30);
    button_all_->setPosition(bounds().x + (200), bounds().y + (300));
    button_ok_->setPosition(bounds().x + (300), bounds().y + (300));
    setPosition(w / 2 - 250, 150);
    setTextPosition(20, -30);
    for (auto* head : heads_)
    {
        onClick(*head, ui::co_invoke([this, head](UiFlow) -> UiTask<void>
                           {
                               if (mode_ == 0)
                               {
                                   role_ = head->getRole();
                                   if (role_ && (!item_ || role_->canUseItem(item_)))
                                   {
                                       co_await completeWithResult(0);
                                   }
                               }
                               else
                               {
                                   head->setResult(head->getResult() == 0 ? -1 : 0);
                               }
                           }));
    }
    auto selectAll = ui::co_invoke([this](UiFlow) -> UiTask<void>
        {
            const bool all = std::ranges::all_of(heads_, [](auto* head)
                {
                    return head->getResult() == 0;
                });
            for (auto* head : heads_)
            {
                head->setResult(all ? -1 : 0);
            }
            co_return;
        });
    onClick(*button_all_, selectAll);
    onShortcut(K_A, std::move(selectAll));
    auto confirm = ui::co_invoke([this](UiFlow) -> UiTask<void>
        {
            if (mode_ == 1 && !getRoles().empty())
            {
                co_await completeWithResult(0);
            }
        });
    onClick(*button_ok_, confirm);
    onShortcut(K_O, std::move(confirm));
}

TeamMenu::~TeamMenu()
{
}

Role* TeamMenu::getRole()
{
    return role_;
}

std::vector<Role*> TeamMenu::getRoles()
{
    std::vector<Role*> roles;
    for (auto h : heads_)
    {
        if (h->getResult() == 0 && h->getRole())
        {
            roles.push_back(h->getRole());
        }
    }
    return roles;
}

void TeamMenu::draw()
{
    Engine::getInstance()->fillColor({ 0, 0, 0, 128 }, 0, 0, -1, -1);
    TextBox::draw();
}

bool TeamMenu::onCancel()
{
    if (mode_ == 0)
    {
        role_ = nullptr;
        result_ = -1;
        return completeFromInput(result_);
    }
    return true;
}

void TeamMenu::onInputStateTick()
{
    if (mode_ == 0)
    {
        if (item_)
        {
            for (auto h : heads_)
            {
                //if (h->getState() != NodeNormal && !GameUtil::canUseItem(h->getRole(), item_))
                //{
                //    h->setState(NodeNormal);
                //}
            }
        }
    }
    if (mode_ == 1)
    {
        for (auto h : heads_)
        {
            if (h->getResult() == 0)
            {
                h->setText("已選中");
                h->setAlwaysLight(1);
            }
            else
            {
                h->setText("");
                h->setAlwaysLight(0);
            }
        }
        //getChild(active_child_)->setState(NodePress);
    }
    if (force_main_ && !heads_.empty())
    {
        heads_[0]->setResult(0);
    }
    return;
}

UiTask<int> TeamMenu::run(UiFlow& ui)
{
    auto& view = *this;
    for (int i = 0; i < TEAMMATE_COUNT; i++)
    {
        auto r = Save::getInstance()->getTeamMate(i);
        if (r)
        {
            view.heads_[i]->setRole(r);
            if (view.mode_ == 0 && view.item_)
            {
                if (!r->canUseItem(view.item_))
                {
                    view.heads_[i]->setText("不適合");
                }
                if (r->PracticeItem == view.item_->ID || r->Equip0 == view.item_->ID || r->Equip1 == view.item_->ID)
                {
                    view.heads_[i]->setText("使用中");
                }
            }
        }
    }
    if (view.mode_ == 0)
    {
        view.button_all_->setVisible(false);
        view.button_ok_->setVisible(false);
    }
    for (auto h : view.heads_)
    {
        h->setVisible(h->getRole());
    }
    co_return co_await ui.run(view);
}
