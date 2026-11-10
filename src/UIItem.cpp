#include "UiFlow.h"
#include "UIItem.h"
#include "Event.h"
#include "Font.h"
#include "GameUtil.h"
#include "MainScene.h"
#include "Save.h"
#include "ShowRoleDifference.h"
#include "TeamMenu.h"
#include "UI.h"

UIItem::UIItem()
{
    item_buttons_.resize(line_count_ * item_each_line_);

    for (int i = 0; i < item_buttons_.size(); i++)
    {
        auto b = std::make_shared<Button>();
        addChild(b);
        item_buttons_[i] = b;
        b->setPosition(i % item_each_line_ * 85 + 40, i / item_each_line_ * 85 + 100);
        b->setAlpha(192);
        //b->setTexture("item", Save::getInstance()->getItemByBagIndex(i)->ID);
    }
    title_ = std::make_shared<MenuText>();
    title_->setStrings({ "劇情", "兵器", "護甲", "丹藥", "暗器", "拳經", "劍譜", "刀錄", "奇門", "心法" });
    title_->setFontSize(24);
    title_->arrange(40, 50, 64, 0);
    title_->setLRStyle(1);
    addChild(title_);

    cursor_ = std::make_shared<TextBox>();
    cursor_->setTexture("title", 127);
    cursor_->setVisible(false);
    addChild(cursor_);

    active_child_ = 0;
    getChild(0)->setState(NodePass);

    drag_item_ = std::make_shared<Button>();
    drag_item_->setTexture("item", -1);
    drag_item_->setAlpha(128);
    addChild(drag_item_);
}

UIItem::~UIItem()
{
}

void UIItem::setForceItemType(std::set<int> f)
{
    force_item_type_ = f;
    if (!f.empty())
    {
        title_->setAllChildVisible(false);
        for (auto& i : f)
        {
            title_->getChild(i)->setVisible(true);
        }
    }
    else
    {
        title_->setAllChildVisible(true);
    }
    title_->arrange(40, 50, 64, 0);
}

//原分类：0剧情，1装备，2秘笈，3药品，4暗器
//详细分类："0劇情", "1兵器", "2護甲", "3丹藥", "4暗器", "5拳經", "6劍譜", "7刀錄", "8奇門", "9心法"
int UIItem::getItemDetailType(Item* item)
{
    if (item == nullptr)
    {
        return -1;
    }
    if (item->ItemType == 0)
    {
        return 0;
    }
    else if (item->ItemType == 1)
    {
        if (item->EquipType == 0)
        {
            return 1;
        }
        return 2;
    }
    else if (item->ItemType == 3)
    {
        return 3;
    }
    else if (item->ItemType == 4)
    {
        return 4;
    }
    else if (item->ItemType == 2)
    {
        auto m = Save::getInstance()->getMagic(item->MagicID);
        if (m)
        {
            //吸取内力类归为9
            if (m->HurtType == 0)
            {
                return m->MagicType + 4;
            }
        }
        return 9;
    }
    //未知的种类当成剧情
    return 0;
}

void UIItem::geItemsByType(int item_type)
{
    available_items_.clear();
    for (int i = 0; i < ITEM_IN_BAG_COUNT; i++)
    {
        auto item = Save::getInstance()->getItemByBagIndex(i);
        if (getItemDetailType(item) == item_type)
        {
            if (role_ == nullptr || role_ && role_->canUseItem(item))
            {
                available_items_.push_back(item);
            }
        }
    }
}

void UIItem::checkCurrentItem()
{
    //强制停留在某类物品
    if (force_item_type_.size() == 1)
    {
        //title_.setResult(force_item_type_);
        title_->forceActiveChild(*force_item_type_.begin());
    }
    int active = title_->getActiveChildIndex();
    title_->getChild(active)->setState(NodePass);
    geItemsByType(active);
    int type_item_count = available_items_.size();
    //从这里计算出左上角可以取的最大值
    //计算方法：先计算出总行数，减去可见行数，乘以每行成员数
    max_leftup_ = ((type_item_count + item_each_line_ - 1) / item_each_line_ - line_count_) * item_each_line_;
    if (max_leftup_ < 0)
    {
        max_leftup_ = 0;
    }

    leftup_index_ = GameUtil::limit(leftup_index_, 0, max_leftup_);

    //计算被激活的按钮
    current_button_ = nullptr;
    for (int i = 0; i < item_buttons_.size(); i++)
    {
        auto button = item_buttons_[i];
        int index = i + leftup_index_;
        auto item = getAvailableItem(index);
        if (item)
        {
            button->setTexture("item", item->ID);
        }
        else
        {
            button->setTexture("item", -1);
        }
        if (button->getState() == NodePass || button->getState() == NodePress)
        {
            current_button_ = button;
            //result_ = current_item_->ID;
        }
    }

    //计算被激活的按钮对应的物品
    current_item_ = nullptr;
    if (current_button_)
    {
        int x, y;
        current_button_->getPosition(x, y);
        current_item_ = Save::getInstance()->getItem(current_button_->getTexutreID());
        //让光标显示出来
        if (current_button_->getState() == NodePass)
        {
            x += 2;
        }
        if (current_button_->getState() == NodePress)
        {
            y += 2;
        }
        cursor_->setPosition(x, y);
        cursor_->setVisible(true);
    }
    else
    {
        cursor_->setVisible(false);
    }
}

Item* UIItem::getAvailableItem(int i)
{
    if (i >= 0 && i < available_items_.size())
    {
        return available_items_[i];
    }
    return nullptr;
}

Widget* UIItem::focusedChild()
{
    return focus_ == Focus::Categories ? title_.get() : Menu::focusedChild();
}

void UIItem::onEvent(EngineEvent& event)
{
    checkCurrentItem();
    if (event.type != EVENT_KEY_DOWN)
    {
        return;
    }
    if (focus_ == Focus::Categories)
    {
        if (event.key.key == K_DOWN || event.key.key == K_S)
        {
            focus_ = Focus::Items;
        }
    }
    else
    {
        switch (event.key.key)
        {
        case K_LEFT:
        case K_A:
            moveSelection(DirectLeft);
            break;
        case K_UP:
        case K_W:
            moveSelection(DirectUp);
            break;
        case K_RIGHT:
        case K_D:
            moveSelection(DirectRight);
            break;
        case K_DOWN:
        case K_S:
            moveSelection(DirectDown);
            break;
        default:
            break;
        }
    }
    checkCurrentItem();
}

void UIItem::moveSelection(Direct direction)
{
    switch (direction)
    {
    case DirectLeft:
        if (active_child_ > 0)
        {
            --active_child_;
        }
        else if (leftup_index_ > 0)
        {
            leftup_index_ -= item_each_line_;
            active_child_ = item_each_line_ - 1;
        }
        break;
    case DirectRight:
        if (active_child_ < item_each_line_ * line_count_ - 1)
        {
            ++active_child_;
        }
        else if (leftup_index_ < max_leftup_)
        {
            leftup_index_ += item_each_line_;
            active_child_ = item_each_line_ * (line_count_ - 1);
        }
        break;
    case DirectUp:
        if (active_child_ < item_each_line_ && leftup_index_ == 0)
        {
            focus_ = Focus::Categories;
        }
        else if (active_child_ < item_each_line_)
        {
            leftup_index_ -= item_each_line_;
        }
        else
        {
            active_child_ -= item_each_line_;
        }
        break;
    case DirectDown:
        if (active_child_ < item_each_line_ * (line_count_ - 1))
        {
            active_child_ += item_each_line_;
        }
        else
        {
            leftup_index_ += item_each_line_;
        }
        break;
    default:
        break;
    }
    forceActiveChild();
}

void UIItem::onInputStateTick()
{
    auto* engine = Engine::getInstance();
    if (focus_ == Focus::Items)
    {
        // 物品格取得焦點時，肩鍵仍可作為切換分類的快捷鍵。
        title_->navigateWithGamepad();
    }
    Direct direction = DIrectNone;
    if (engine->gameControllerGetButton(GAMEPAD_BUTTON_DPAD_LEFT))
    {
        direction = DirectLeft;
    }
    if (engine->gameControllerGetButton(GAMEPAD_BUTTON_DPAD_RIGHT))
    {
        direction = DirectRight;
    }
    if (engine->gameControllerGetButton(GAMEPAD_BUTTON_DPAD_UP))
    {
        direction = DirectUp;
    }
    if (engine->gameControllerGetButton(GAMEPAD_BUTTON_DPAD_DOWN))
    {
        direction = DirectDown;
    }
    if (direction != DIrectNone)
    {
        engine->setInterValControllerPress(100);
        if (focus_ == Focus::Categories && direction == DirectDown)
        {
            focus_ = Focus::Items;
        }
        else if (focus_ == Focus::Items)
        {
            moveSelection(direction);
        }
    }
    checkCurrentItem();
}

Widget::PointerResult UIItem::onPointerEvent(const PointerEvent& event)
{
    checkCurrentItem();
    if (event.phase == PointerPhase::ButtonDown)
    {
        focus_ = title_->inSideUi(event.uiPosition.x, event.uiPosition.y) ? Focus::Categories : Focus::Items;
        if (focus_ == Focus::Categories)
        {
            // 分類列自行處理點擊，不改寫物品格保留的選取位置。
            return PointerResult::Ignored;
        }
    }
    if (event.phase == PointerPhase::Wheel)
    {
        leftup_index_ += event.wheel.y > 0 ? -item_each_line_ : item_each_line_;
        return PointerResult::Handled;
    }
    if (event.button != SDL_BUTTON_LEFT)
    {
        return Menu::onPointerEvent(event);
    }
    if (event.phase == PointerPhase::ButtonDown && drag_item_->getTexutreID() < 0 && current_button_)
    {
        drag_item_->setTexture("item", current_button_->getTexutreID());
    }
    if (drag_item_->getTexutreID() >= 0)
    {
        current_item_ = Save::getInstance()->getItem(drag_item_->getTexutreID());
        int w = 0;
        int h = 0;
        drag_item_->getSize(w, h);
        drag_item_->setPosition(
            static_cast<int>(event.uiPosition.x) - w / 2,
            static_cast<int>(event.uiPosition.y) - h / 2);
        if (event.phase == PointerPhase::ButtonUp || event.phase == PointerPhase::Cancel)
        {
            drag_item_->setTexture("item", -1);
        }
        return PointerResult::Handled;
    }
    return Menu::onPointerEvent(event);
}

void UIItem::showItemProperty(Item* item)
{
    if (item == nullptr)
    {
        return;
    }
    //物品名和数量
    Font::getInstance()->draw(item->Name, 24, x_ + 10, y_ + 370, { 255, 255, 255, 255 });
    Font::getInstance()->draw(std::to_string(Save::getInstance()->getItemCountInBag(current_item_->ID)), 24, x_ + 260, y_ + 370, { 255, 255, 255, 255 });

    //使用者
    std::string str;
    if (item->User >= 0)
    {
        auto role = Save::getInstance()->getRole(item->User);
        if (role)
        {
            str = std::format("[使用者：{}]", role->Name);
        }
    }

    int l0 = Font::getInstance()->draw(item->Introduction + str, 20, x_ + 20, y_ + 400, { 255, 255, 255, 255 });

    int x = 10, y = 410 + 20 * l0;
    int size = 20;
    int l;

    //以下显示物品的属性
    Color c = { 255, 215, 0, 255 };

    //特别判断罗盘
    if (item->isCompass())
    {
        int man_x, man_y;
        MainScene::getInstance()->getManPosition(man_x, man_y);
        auto str = std::format("當前坐標 {}, {}", man_x, man_y);
        addOneProperty(str, 1);
        y = showAddedProperty(size, c, x, y);
    }

    //剧情物品不继续显示了
    if (item->ItemType == 0)
    {
        return;
    }

    //Font::getInstance()->draw("效果：", size, x_ + x, y_ + y, c);
    //y += size + 10;

    addOneProperty("生命{:+}", item->AddHP);
    addOneProperty("生命上限{:+}", item->AddMaxHP);
    addOneProperty("內力{:+}", item->AddMP);
    addOneProperty("內力上限{:+}", item->AddMaxMP);
    addOneProperty("體力{:+}", item->AddPhysicalPower);
    addOneProperty("中毒{:+}", item->AddPoison);

    addOneProperty("攻擊{:+}", item->AddAttack);
    addOneProperty("輕功{:+}", item->AddSpeed);
    addOneProperty("防禦{:+}", item->AddDefence);

    addOneProperty("醫療{:+}", item->AddMedicine);
    addOneProperty("用毒{:+}", item->AddUsePoison);
    addOneProperty("解毒{:+}", item->AddDetoxification);
    addOneProperty("抗毒{:+}", item->AddAntiPoison);

    addOneProperty("拳掌{:+}", item->AddFist);
    addOneProperty("御劍{:+}", item->AddSword);
    addOneProperty("耍刀{:+}", item->AddKnife);
    addOneProperty("特殊兵器{:+}", item->AddUnusual);
    addOneProperty("暗器{:+}", item->AddHiddenWeapon);

    addOneProperty("作弊{:+}", item->AddKnowledge);
    addOneProperty("道德{:+}", item->AddMorality);
    addOneProperty("攻擊帶毒{:+}", item->AddAttackWithPoison);

    addOneProperty("內力調和", int(item->ChangeMPType == 2));
    addOneProperty("雙擊", int(item->AddAttackTwice == 1));

    auto magic = Save::getInstance()->getMagic(item->MagicID);
    if (magic)
    {
        auto str = std::format("習得武學{}", magic->Name);
        addOneProperty(str, 1);
    }
    l = showAddedProperty(size, c, x, y);
    //以下显示物品需求

    //药品和暗器类不继续显示了
    if (item->ItemType == 3 || item->ItemType == 4)
    {
        return;
    }

    y += l * size + 10;    //换行
    c = { 224, 170, 255, 255 };
    //Font::getInstance()->draw("需求：", size, x_ + x, y_ + y, c);
    //y += size + 10;
    auto role = Save::getInstance()->getRole(item->OnlySuitableRole);
    if (role)
    {
        auto str = std::format("僅適合{}", role->Name);
        addOneProperty(str, 1);
    }

    addOneProperty("內力{}", item->NeedMP);
    addOneProperty("攻擊{}", item->NeedAttack);
    addOneProperty("輕功{}", item->NeedSpeed);

    addOneProperty("醫療{}", item->NeedMedicine);
    addOneProperty("用毒{}", item->NeedUsePoison);
    addOneProperty("解毒{}", item->NeedDetoxification);

    addOneProperty("拳掌{}", item->NeedFist);
    addOneProperty("御劍{}", item->NeedSword);
    addOneProperty("耍刀{}", item->NeedKnife);
    addOneProperty("特殊兵器{}", item->NeedUnusual);
    addOneProperty("暗器{}", item->NeedHiddenWeapon);

    addOneProperty("資質{}", item->NeedIQ);

    if (item->NeedMPType == 0)
    {
        addOneProperty("陰性內力");
    }
    if (item->NeedMPType == 1)
    {
        addOneProperty("陽性內力");
    }

    addOneProperty("基礎經驗{}", item->NeedExp);

    if (item->NeedMaterial >= 0)
    {
        std::string str = "耗費";
        str += Save::getInstance()->getItem(item->NeedMaterial)->Name;
        addOneProperty(str, 1);
    }

    l = showAddedProperty(size, c, x, y);

    y += l * size + 10;
    c = { 51, 250, 255, 255 };
    for (int i = 0; i < 5; i++)
    {
        int make = item->MakeItem[i];
        if (make >= 0)
        {
            std::string str = Save::getInstance()->getItem(make)->Name;
            //str += " %d";
            addOneProperty(str, item->MakeItemCount[i]);
        }
    }
    showAddedProperty(size, c, x, y);
}

void UIItem::addOneProperty(const std::string& format_str, int v)
{
    if (v != 0)
    {
        properties_.push_back(std::format(std::runtime_format(format_str), v));
    }
}

void UIItem::addOneProperty(const std::string& format_str)
{
    properties_.push_back(format_str);
}

//返回值为行数
int UIItem::showAddedProperty(int size, Color c, int x, int y)
{
    int line = 1;
    for (auto& str : properties_)
    {
        int draw_length = size * Font::getTextDrawSize(str) / 2 + size;
        int x1 = x + draw_length;
        if (x1 > 700)
        {
            x = 10;
            y += size + 5;
            line++;
        }
        Font::getInstance()->draw(str, size, x_ + x, y_ + y, c);
        x += draw_length;
    }
    properties_.clear();
    return line;
}

bool UIItem::onConfirm()
{
    checkCurrentItem();
    if (focus_ == Focus::Categories)
    {
        return true;
    }
    return commands_.publish({ UiCommand::Kind::Confirm, current_item_ ? current_item_->ID : -1 }) == UiPublishResult::Accepted;
}

bool UIItem::onCancel()
{
    return commands_.publish({ UiCommand::Kind::Cancel }) == UiPublishResult::Accepted;
}

UiTask<void> UIItem::handleAction(UiFlow& ui, UiCommand action)
{
    auto& view = *this;
    if (action.kind == UiCommand::Kind::Cancel)
    {
        view.completed_ = true;
        view.result_ = -1;
        co_return;
    }
    switch (action.kind)
    {
    case UiCommand::Kind::Confirm:
    {
        view.current_item_ = action.value >= 0 ? Save::getInstance()->getItem(action.value) : nullptr;
        /*current_item_ = nullptr;
        for (int i = 0; i < item_buttons_.size(); i++)
        {
            auto button = item_buttons_[i];
            if (button->getState() == NodePress)
            {
                auto item = getAvailableItem(i + leftup_index_);
                current_item_ = item;
            }
        }*/

        if (view.current_item_ == nullptr)
        {
            co_return;
        }

        //在使用剧情物品的时候，返回一个结果，主UI判断此时可以退出
        if (view.current_item_->ItemType == 0)
        {
            view.result_ = view.current_item_->ID;
        }
        //如果已经指定了使用者，则不再询问
        if (view.role_)
        {
            view.select_user_ = false;
        }
        if (view.select_user_)
        {
            auto& mainUi = *UI::getInstance();
            const bool wasVisible = mainUi.getVisible();
            mainUi.setVisible(false);
            UiScopeExit restoreUi([&]
                                  {
                                      mainUi.setVisible(wasVisible);
                                  });
            Role* role = view.try_role_;
            if (view.current_item_->ItemType == 3)
            {
                if (!role)
                {
                    auto team_menu = std::make_shared<TeamMenu>();
                    team_menu->setItem(view.current_item_);
                    team_menu->setText(std::format("誰要使用{}", view.current_item_->Name));
                    co_await team_menu->run(ui);
                    role = team_menu->getRole();
                }
                if (role && role->canUseItem(view.current_item_))
                {
                    Role r = *role;
                    role->useItem(view.current_item_);
                    auto df = std::make_shared<ShowRoleDifference>(&r, role);
                    df->setText(std::format("{}服用{}", role->Name, view.current_item_->Name));
                    co_await ui.choose(*df);
                    Event::getInstance()->addItemWithoutHint(view.current_item_->ID, -1);
                }
            }
            else if (view.current_item_->ItemType == 1 || view.current_item_->ItemType == 2)
            {
                if (!role)
                {
                    auto team_menu = std::make_shared<TeamMenu>();
                    team_menu->setItem(view.current_item_);
                    auto format_str = "誰要修煉{}";
                    if (view.current_item_->ItemType == 1)
                    {
                        format_str = "誰要裝備{}";
                    }
                    team_menu->setText(std::format(std::runtime_format(format_str), view.current_item_->Name));
                    co_await team_menu->run(ui);
                    role = team_menu->getRole();
                }
                if (role && role->canUseItem(view.current_item_))
                {
                    role->equip(view.current_item_);
                }
            }
            else if (view.current_item_->ItemType == 4)
            {
                //似乎不需要特殊处理
            }
        }
        if (ui.ownsInput(view))
        {
            view.setComplete(true);
        }
        co_return;
    }
    default:
        break;
    }
}

UiTask<int> UIItem::run(UiFlow& ui)
{
    auto& view = *this;
    auto presentation = ui.show(view);
    while (!view.isComplete())
    {
        co_await view.handleAction(ui, co_await presentation.waitFor(view.commands()));
    }
    co_return view.getResult();
}
