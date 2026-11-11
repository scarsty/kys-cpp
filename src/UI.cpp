#include "UI.h"
#include "GameUtil.h"
#include "Head.h"
#include "Save.h"
#include "UiFlow.h"
#include <algorithm>
#include <array>

UI::UI()
{
    button_status_ = addChild<Button>();
    button_status_->setTexture("title", 122);
    button_status_->setAlpha(192);
    button_item_ = addChild<Button>();
    button_item_->setTexture("title", 124);
    button_item_->setAlpha(192);
    button_system_ = addChild<Button>();
    button_system_->setTexture("title", 125);
    button_system_->setAlpha(192);
    button_status_->setPosition(10, 10);
    button_item_->setPosition(90, 10);
    button_system_->setPosition(170, 10);
    heads_ = addChild<Menu>();
    for (int i = 0; i < TEAMMATE_COUNT; i++)
    {
        auto h = heads_->addChild<Head>();
        h->setPosition(20, 60 + i * 90);
        heads_ptrs_.push_back(h);
    }
    heads_->getChild(0)->setState(NodePass);

    ui_index_ = getChildCount(); // UI的索引，方便在其他地方使用
    // 内容最后画，拖拽时显示在头像上方
    ui_status_ = addChild<UIStatus>();
    ui_item_ = addChild<UIItem>();
    ui_system_ = addChild<UISystem>();
    ui_status_->setPosition(300, 0);
    ui_item_->setPosition(300, 0);
    ui_system_->setPosition(300, 0);
    selectPage(0);
    active_child_ = ui_index_;

    setIsDark(1);
    result_ = -1;    //非负：物品id，负数：其他情况，再定
    int page{ };
    for (const auto& button : { button_status_, button_item_, button_system_ })
    {
        onClick(*button, ui::co_invoke([this, page = page++](UiFlow) -> UiTask<void>
                             {
                                 selectPage(page);
                                 co_return;
                             }));
    }
    for (int i = 0; i < heads_ptrs_.size(); ++i)
    {
        onClick(*heads_ptrs_[i], ui::co_invoke([this, i](UiFlow) -> UiTask<void>
                                     {
                                         current_head_ = i;
                                         refreshHeads();
                                         co_return;
                                     }));
    }
    for (int i = 0; i < ui_item_->item_buttons_.size(); ++i)
    {
        onClick(*ui_item_->item_buttons_[i], [this, i](UiFlow ui)
            {
                return useItem(std::move(ui), i);
            });
    }
    for (int i = 0; i < ui_system_->title_->getChildCount(); ++i)
    {
        onClick(*ui_system_->title_->getChild(i), [this, i](UiFlow ui)
            {
                return systemAction(std::move(ui), i);
            });
    }
    onDismiss(ui::co_invoke([this](UiFlow) -> UiTask<void>
        {
            completeWithResult(-1);
            co_return;
        }));
}

UI::~UI()
{
}

void UI::draw()
{
    //Engine::getInstance()->fillColor({ 0, 0, 0, 128 }, 0, 0, -1, -1);
}

void UI::onPresentation()
{
    result_ = -1;
    selectPage(current_button_);
    refreshHeads();
}

void UI::selectPage(int page)
{
    assert(page >= 0 && page < 3);
    current_button_ = page;
    const std::array<Widget*, 3> pages{ui_status_, ui_item_, ui_system_};
    for (int index = 0; index < pages.size(); ++index)
        pages[index]->setVisible(index == page);
    active_child_ = pages[page]->getTag();
    button_status_->setState(page == 0 ? NodePass : NodeNormal);
    button_item_->setState(page == 1 ? NodePass : NodeNormal);
    button_system_->setState(page == 2 ? NodePass : NodeNormal);
    refreshHeads();
}

void UI::refreshHeads()
{
    for (int i = 0; i < TEAMMATE_COUNT; ++i)
    {
        auto& head = heads_ptrs_[i];
        auto* role = Save::getInstance()->getTeamMate(i);
        head->setRole(role);
        head->setVisible(role != nullptr);
        if (!role)
        {
            continue;
        }
        if (current_button_ == 0 && head->getState() == NodePass)
        {
            current_head_ = i;
        }
        head->setText("");
        if (current_button_ == 1)
        {
            if (auto* item = ui_item_->getCurrentItem())
            {
                if (role->Equip0 == item->ID || role->Equip1 == item->ID || role->PracticeItem == item->ID)
                {
                    head->setText("使用中");
                }
                if (role->canUseItem(item))
                {
                    head->setState(NodePass);
                }
            }
        }
    }
    ui_status_->setRole(Save::getInstance()->getTeamMate(current_head_));
    heads_->setUDStyle(1);
}

void UI::onEvent(EngineEvent& event)
{
    if (event.type == EVENT_KEY_UP && event.key.key >= K_1 && event.key.key <= K_3)
    {
        selectPage(event.key.key - K_1);
    }
    refreshHeads();
}

bool UI::onNavigate(UiNavigation navigation)
{
    if (current_button_ != 0 ||
        (navigation.action != UiNavigation::PageUp && navigation.action != UiNavigation::PageDown))
        return false;
    const bool handled = heads_->onNavigate(navigation);
    refreshHeads();
    return handled;
}

void UI::onInputStateTick()
{
    auto* engine = Engine::getInstance();
    int page = current_button_;
    if (engine->gameControllerGetAxis(GAMEPAD_AXIS_LEFT_TRIGGER))
    {
        --page;
    }
    if (engine->gameControllerGetAxis(GAMEPAD_AXIS_RIGHT_TRIGGER))
    {
        ++page;
    }
    page = std::clamp(page, 0, 2);
    if (page != current_button_)
    {
        engine->setInterValControllerPress(200);
        selectPage(page);
    }
    refreshHeads();
}

Widget::PointerResult UI::onPointerEvent(const PointerEvent& event)
{
    refreshHeads();
    if (current_button_ == 1)
    {
        Role* role{ };
        for (const auto& head : heads_ptrs_)
        {
            if (head->inSideUi(event.uiPosition.x, event.uiPosition.y))
            {
                role = head->getRole();
            }
        }
        ui_item_->setTryRole(role);
    }
    return PointerResult::Ignored;
}

void UI::backRun()
{
    refreshHeads();
    for (const auto& head : heads_ptrs_)
    {
        if (current_button_ == 2 || (current_button_ == 0 && head->getRole() == ui_status_->getRole()))
        {
            head->setState(NodePress);
        }
    }
}

UiTask<void> UI::useItem(UiFlow ui, int index)
{
    auto* item = ui_item_->getAvailableItem(index + ui_item_->leftup_index_);
    if (!item)
    {
        co_return;
    }
    const int id = item->ID;
    const int type = item->ItemType;
    co_await ui_item_->useItem(std::move(ui), id);
    if (type == 0)
    {
        completeWithResult(id);
    }
}

UiTask<void> UI::systemAction(UiFlow ui, int index)
{
    co_await ui_system_->selectAction(std::move(ui), index);
    if (ui_system_->getResult() == 0)
    {
        completeWithResult(-1);
    }
}
