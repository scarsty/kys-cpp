#pragma once
#include "BattleSceneAct.h"
#include "Head.h"
#include "UIKeyConfig.h"
#include <deque>
#include <unordered_map>

//j轻攻击，i重攻击，m闪身
//每场战斗可以选择从4种武学中选择轻重
//硬直，判定范围，威力，消耗体力，在不攻击的时候可以回复体力

class BattleSceneRTS : public BattleSceneAct
{
public:
    BattleSceneRTS();
    BattleSceneRTS(int id);
    virtual ~BattleSceneRTS();

    //继承自基类的函数
    virtual void draw() override;
    virtual void dealEvent(EngineEvent& e) override;    //战场主循环
    void updateFrame() override;
    virtual void dealEvent2(EngineEvent& e) override;    //用于停止自动
    virtual void onEntrance() override;
    virtual void onExit() override;

    virtual void backRun1();
    void Action(Role* r);
    void AI(Role* r);
    virtual void onPressedCancel() override;

protected:
    std::shared_ptr<Menu> menu_;
    std::vector<std::shared_ptr<Button>> button_magics_;
    std::shared_ptr<Button> button_item_;
    std::shared_ptr<TextBox> show_auto_;
    std::vector<std::shared_ptr<Head>> team_heads_;

    void renderExtraRoleInfo(Role* r, int x, int y) override;
    //int calHurt(Role* r0, Role* r1);
    virtual int checkResult() override;
    virtual void setRoleInitState(Role* r) override;
    Role* findNearestEnemy(int team, Pointf p);
    Role* findFarthestEnemy(int team, Pointf p);
    int calCast(int act_type, int operation_type, Role* r);
    int calCoolDown(int act_type, int operation_type, Role* r);

    void defaultMagicEffect(AttackEffect& ae, Role* r);
    virtual int calRolePic(Role* r, int style, int frame) override;

    int calMagicHurt(Role* r1, Role* r2, Magic* magic, int dis = -1) override
    {
        //计算武学对单人的伤害
        //注意原公式中距离为1是无衰减的
        //即时战斗，降低每一次攻击的威力，否则打得太快了
        return BattleScene::calMagicHurt(r1, r2, magic, 1) / 20.0;
    }

    void makeSpecialMagicEffect();

private:
    struct EnemyHitRegion
    {
        Role* role;
        Rect sprite;
        Point feet;
        Pointf position;
    };

    struct MoveOrder
    {
        std::vector<Point> path;
        int blocked_frames = 0;
        std::size_t segment = 0;
    };

    std::vector<Role*> selected_roles_;
    std::vector<EnemyHitRegion> enemy_hit_regions_;
    bool selecting_ = false;
    bool panning_ = false;
    bool pan_dragged_ = false;
    bool hid_system_cursor_ = false;
    Point pan_start_;
    std::unordered_map<Role*, Role*> attack_targets_;
    std::unordered_map<Role*, Role*> retaliation_targets_;
    std::unordered_map<Role*, MoveOrder> move_orders_;
    double camera_update_ticks_ = 0;
    int simulation_tick_ = 0;
    int simulation_frame_ = 0;
    Point selection_start_;
    Point selection_end_;

    void handleSelectionEvent(EngineEvent& e);
    void issueMoveOrder(int x, int y);
    bool canMoveDirectly(Role* role, Point destination);
    bool followMoveOrder(Role* role);
    void adjustClassicRoleDrawInfo(Role* role, ClassicDrawInfo& info) override;
    Role* enemyAt(int x, int y) const;
    void drawAttackCursor();
    void setAttackCursorActive(bool active);
    Rect selectionRect() const;
    void updateEdgeScroll();
    void clampCameraPosition();
    void drawBattleHUD();
    Point minimapPosition(Pointf position, const Rect& bounds) const;
    int hudTop() const;
    bool isAttackTargetValid(const Role* role, Role* target) const;
    static int attackRange(const Magic* magic);
    Role* defenseTarget(Role* role, Role* preferred, Role* nearest) const;
    Role* commandTarget(Role* role);
};
