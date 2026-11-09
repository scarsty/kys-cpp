#pragma once
#include "UiFlow.h"
#include "Head.h"
#include "Menu.h"
#include "UIItem.h"

class BattleScene;

//注意，AI选择行动的行为也在这里面
class BattleActionMenu : public MenuText
{
public:
    [[nodiscard]] UiTask<int> run(UiFlow& ui);
    BattleActionMenu(BattleScene* b);
    virtual ~BattleActionMenu();

    //virtual void onEntrance() override;

    Role* role_ = nullptr;
    void setRole(Role* r);

    void onEvent(EngineEvent& e) override;

    BattleScene* battle_scene_ = nullptr;

    int autoSelect(Role* role);

    MapSquareInt distance_layer_;

    void calDistanceLayer(int x, int y, int max_step = 64);

    struct AIAction
    {
        int Action;
        double point = 0;
        int MoveX, MoveY;
        int ActionX, ActionY;
        Magic* magic = nullptr;
        Item* item = nullptr;
    };

    void setAIActionToRole(AIAction& aa, Role* role)
    {
        role->AI_Action = aa.Action;
        role->AI_MoveX = aa.MoveX;
        role->AI_MoveY = aa.MoveY;
        role->AI_ActionX = aa.ActionX;
        role->AI_ActionY = aa.ActionY;
        role->AI_Magic = aa.magic;
        role->AI_Item = aa.item;
    }

    void getFarthestToAll(Role* role, std::vector<Role*> roles, int& x, int& y);
    void getNearestPosition(int x0, int y0, int& x, int& y);
    Role* getNearestRole(Role* role, std::vector<Role*> roles);
    void calAIActionNearest(Role* r2, AIAction& aa, Role* r_temp = nullptr);
    int calNeedActionDistance(AIAction& aa);
};

class BattleMagicMenu : public MenuText
{
public:
    [[nodiscard]] UiTask<int> run(UiFlow& ui);

public:
    BattleMagicMenu() { setPosition(160, 200); }
    virtual ~BattleMagicMenu() {}

    Role* role_ = nullptr;
    Magic* magic_ = nullptr;
    void setRole(Role* r);

    Magic* getMagic() { return magic_; }

    virtual bool onConfirm() override;
    virtual bool onCancel() override
    {
        magic_ = nullptr;
        completeWithResult(-1);
        return true;
    }
};

class BattleEquipItemMenu : public MenuText
{
public:
    [[nodiscard]] UiTask<int> run(UiFlow& ui);

public:
    BattleEquipItemMenu() { setPosition(20, 20); }
    virtual ~BattleEquipItemMenu() {}

    Role* role_ = nullptr;
    Item* item_ = nullptr;
    void setRole(Role* r);

    Item* getItem() { return item_; }

    virtual bool onConfirm() override;
    virtual bool onCancel() override
    {
        item_ = nullptr;
        completeWithResult(-1);
        return true;
    }
};

class BattleItemMenu : public UIItem
{
public:
    [[nodiscard]] UiTask<int> run(UiFlow& ui);

public:
    BattleItemMenu();
    virtual ~BattleItemMenu() {}

private:
    Role* role_ = nullptr;

public:
    void setRole(Role* r) { role_ = r; }
    Role* getRole() { return role_; }

    void addItem(Item* item, int count);


    std::vector<Item*> getAvaliableItems();
    static std::vector<Item*> getAvaliableItems(Role* role, int type);
};
