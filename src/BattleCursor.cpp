#include "UiFlow.h"
#include "BattleCursor.h"
#include "BattleScene.h"
#include "Save.h"

BattleCursor::BattleCursor(BattleScene* b)
{
    head_selected_ = std::make_shared<Head>();
    addChild(head_selected_);
    ui_status_ = std::make_shared<UIStatus>();
    ui_status_->setVisible(false);
    ui_status_->setShowButton(false);
    addChild(ui_status_, 300, 0);
    battle_scene_ = b;
}

BattleCursor::~BattleCursor()
{
}

void BattleCursor::setRoleAndMagic(Role* r, Magic* m /*= nullptr*/, int l /*= 0*/)
{
    role_ = r;
    magic_ = m;
    level_index_ = l;
    head_selected_->setRole(r);
}

void BattleCursor::onEvent(EngineEvent& e)
{
    auto engine = Engine::getInstance();
    if (battle_scene_ == nullptr)
    {
        return;
    }
    if (!role_->isAuto())
    {
        int x = -1, y = -1;
        if (e.type == EVENT_KEY_DOWN)
        {
            int tw = battle_scene_->getTowardsByKey(e.key.key);
            //线型的特殊处理一下
            if (magic_ && magic_->AttackAreaType == 1)
            {
                Scene::getTowardsPosition(role_->X(), role_->Y(), tw, &x, &y);
            }
            else
            {
                Scene::getTowardsPosition(battle_scene_->selectX(), battle_scene_->selectY(), tw, &x, &y);
            }
        }
        if (engine->gameControllerGetButton(GAMEPAD_BUTTON_DPAD_UP))
        {
            Scene::getTowardsPosition(battle_scene_->selectX(), battle_scene_->selectY(), Towards_RightUp, &x, &y);
        }
        if (engine->gameControllerGetButton(GAMEPAD_BUTTON_DPAD_DOWN))
        {
            Scene::getTowardsPosition(battle_scene_->selectX(), battle_scene_->selectY(), Towards_LeftDown, &x, &y);
        }
        if (engine->gameControllerGetButton(GAMEPAD_BUTTON_DPAD_LEFT))
        {
            Scene::getTowardsPosition(battle_scene_->selectX(), battle_scene_->selectY(), Towards_LeftUp, &x, &y);
        }
        if (engine->gameControllerGetButton(GAMEPAD_BUTTON_DPAD_RIGHT))
        {
            Scene::getTowardsPosition(battle_scene_->selectX(), battle_scene_->selectY(), Towards_RightDown, &x, &y);
        }
        setCursor(x, y);
    }
    return;
}

Widget::PointerResult BattleCursor::onPointerEvent(const PointerEvent& event)
{
    if (!battle_scene_ || !role_ || role_->isAuto())
    {
        return Widget::onPointerEvent(event);
    }
    switch (pointer_state_.process(event))
    {
    case BattleCursorPointerAction::UpdateAndCapture:
        updateCursorFromPointer(event.uiPosition);
        return PointerResult::Captured;
    case BattleCursorPointerAction::UpdateAndConfirm:
        updateCursorFromPointer(event.uiPosition);
        onConfirm();
        return PointerResult::Handled;
    case BattleCursorPointerAction::Update:
        updateCursorFromPointer(event.uiPosition);
        return PointerResult::Handled;
    case BattleCursorPointerAction::Cancel:
        return PointerResult::Handled;
    case BattleCursorPointerAction::Ignore:
        return PointerResult::Ignored;
    }
    assert(false);
    return PointerResult::Ignored;
}

void BattleCursor::updateCursorFromPointer(SDL_FPoint position)
{
    int x = -1;
    int y = -1;
    if (magic_ && magic_->AttackAreaType == 1)
    {
        const int towards = battle_scene_->getTowardsByMouse(position.x, position.y);
        Scene::getTowardsPosition(role_->X(), role_->Y(), towards, &x, &y);
    }
    else
    {
        const auto point = battle_scene_->getMousePosition(
            position.x,
            position.y,
            role_->X(),
            role_->Y());
        x = point.x;
        y = point.y;
    }
    setCursor(x, y);
}

void BattleCursor::setCursor(int x, int y)
{
    if (battle_scene_->canSelect(x, y))
    {
        battle_scene_->setSelectPosition(x, y);
        if (head_selected_->getVisible())
        {
            head_selected_->setRole(battle_scene_->getRoleLayer()->data(x, y));
        }
        //ui的设定
        if (ui_status_->getVisible())
        {
            ui_status_->setRole(battle_scene_->getRoleLayer()->data(x, y));
        }
    }
    if (mode_ == Move)
    {
    }
    else if (mode_ == Action)
    {
        battle_scene_->calEffectLayer(role_, battle_scene_->selectX(), battle_scene_->selectY(), magic_, level_index_);
    }
}

UiTask<int> BattleCursor::run(UiFlow& ui)
{
    auto& view = *this;
    auto presentation = ui.open(view);
    if (view.battle_scene_ == nullptr)
    {
        co_return -1;
    }

    int w, h;
    Engine::getInstance()->getWindowSize(w, h);
    view.head_selected_->setPosition(w - 400, h - 150);
    view.battle_scene_->towards_ = view.role_->FaceTowards;

    if (view.role_->isAuto() || view.role_->Networked)
    {
        int x = -1, y = -1;

        if (view.mode_ == BattleCursor::Move)
        {
            if (view.role_->Networked)
            {
                x = view.role_->Network_MoveX;
                y = view.role_->Network_MoveY;
            }
            else
            {
                x = view.role_->AI_MoveX;
                y = view.role_->AI_MoveY;
            }
        }
        else if (view.mode_ == BattleCursor::Action)
        {
            if (view.role_->Networked)
            {
                x = view.role_->Network_ActionX;
                y = view.role_->Network_ActionY;
            }
            else
            {
                x = view.role_->AI_ActionX;
                y = view.role_->AI_ActionY;
            }
        }

        view.setCursor(x, y);
        co_return 0;
    }
    co_return co_await presentation.waitFor(view.decisions());
}
