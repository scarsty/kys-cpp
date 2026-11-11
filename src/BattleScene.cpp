#include "UiFlow.h"
#include "BattleScene.h"
#include "Audio.h"
#include "BattleNetwork.h"    //必须在Audio之前
#include "BattleSceneRenderMath.h"
#include "ChessUiCommon.h"
#include "DrawableOnCall.h"
#include "Event.h"
#include "Font.h"
#include "GameUtil.h"
#include "MainScene.h"
#include "Menu.h"
#include "Random.h"
#include "Save.h"
#include "ShowExp.h"
#include "ShowRoleDifference.h"
#include "TeamMenu.h"
#include "Weather.h"
#include "strfunc.h"
#include <algorithm>
#include <cmath>
#include <string>

namespace
{

UiTask<void> waitAnimationFrames(UiFlow& ui, int count)
{
    for (int frame = 0; frame < count; ++frame)
    {
        co_await ui.nextFrame();
    }
}

constexpr int kFightStyleCount = 5;
constexpr int kFightStyleFallbacks[kFightStyleCount][kFightStyleCount - 1] = {
    {1, 2, 3, 4},
    {4, 2, 3, 0},
    {3, 1, 4, 0},
    {2, 1, 4, 0},
    {1, 2, 3, 0},
};

int firstAvailableFightStyle(const Role* role)
{
    if (!role)
    {
        return -1;
    }
    for (int style = 0; style < kFightStyleCount; style++)
    {
        if (role->FightFrame[style] > 0)
        {
            return style;
        }
    }
    return -1;
}

}

BattleScene::BattleScene()
{
    full_window_ = 1;
    COORD_COUNT = BATTLEMAP_COORD_COUNT;

    earth_layer_.resize(COORD_COUNT);
    building_layer_.resize(COORD_COUNT);
    select_layer_.resize(COORD_COUNT);
    effect_layer_.resize(COORD_COUNT);

    role_layer_.resize(COORD_COUNT);

    battle_menu_ = std::make_shared<BattleActionMenu>(this);
    battle_menu_->setPosition(160, 200);
    head_self_ = std::make_shared<Head>();
    addChild(head_self_);
    battle_cursor_ = std::make_shared<BattleCursor>(this);
    save_ = Save::getInstance();
    semi_real_ = GameUtil::getInstance()->getInt("game", "battle_mode", 0);
    rand_.set_seed();
    prev_music_ = Audio::getInstance()->getCurrentMusic();
}

BattleScene::BattleScene(int id) :
    BattleScene()
{
    setID(id);
}

BattleScene::~BattleScene()
{
    if (KysChess::isChessSceneMusic(prev_music_))
    {
        Audio::getInstance()->playMusic(KysChess::getRandomChessMusic());
    }
    else
    {
        Audio::getInstance()->playMusic(prev_music_);
    }
}

void BattleScene::setID(int id)
{
    battle_id_ = id;
    info_ = BattleMap::getInstance()->getBattleInfo(id);

    BattleMap::getInstance()->copyLayerData(info_->BattleFieldID, 0, &earth_layer_);
    BattleMap::getInstance()->copyLayerData(info_->BattleFieldID, 1, &building_layer_);

    role_layer_.setAll(nullptr);
    select_layer_.setAll(-1);
    effect_layer_.setAll(-1);
}

BattleInfo& BattleScene::modifiableInfo() {
    return *info_;
}

void BattleScene::setExtendedBattleInfo(const std::vector<ExtendedTeammateInfo>& teammates)
{
    extended_teammates_ = teammates;
}

void BattleScene::drawBackground()
{
    Engine::getInstance()->setRenderTarget("scene");
    Engine::getInstance()->fillColor({ 0, 0, 0, 255 }, 0, 0, render_center_x_ * 2, render_center_y_ * 2);

    //地面是否需要亮度的变化，自动人物或者选择位置部分没有运行
    bool need_change_earth_color_ = battle_cursor_->isInputOwner() && !acting_role_->isAuto();

    //一整块地面
    auto earth_texture = Engine::getInstance()->getTexture("earth");
    if (earth_texture)
    {
        Color c = { 255, 255, 255, 255 };
        if (need_change_earth_color_)
        {
            c = { 64, 64, 64, 255 };    //如果地面需要亮度变化，则以画最暗的为主
        }
        Engine::getInstance()->setColor(earth_texture, c);
        auto p = getPositionOnWholeEarth(man_x_, man_y_);
        int w = render_center_x_ * 2;
        int h = render_center_y_ * 2;
        //获取的是中心位置，如贴图应减掉屏幕尺寸的一半
        Rect rect0 = { p.x - render_center_x_ - x_, p.y - render_center_y_ - y_, w, h }, rect1 = { 0, 0, w, h };
        if (rect0.x < 0)
        {
            rect1.x = -rect0.x;
            rect0.x = 0;
        }
        if (rect0.y < 0)
        {
            rect1.y = -rect0.y;
            rect0.y = 0;
        }
        if (rect0.w + rect0.x > COORD_COUNT * TILE_W * 2)
        {
            rect0.w = COORD_COUNT * TILE_W * 2 - rect0.x;
            rect1.w = rect0.w;
        }
        if (rect0.h + rect0.y > COORD_COUNT * TILE_H * 2)
        {
            rect0.h = COORD_COUNT * TILE_H * 2 - rect0.y;
            rect1.h = rect0.h;
        }
        Engine::getInstance()->renderTexture(earth_texture, &rect0, &rect1);
    }
    for (int sum = -view_sum_region_; sum <= view_sum_region_ + 15; sum++)
    {
        for (int i = -view_width_region_; i <= view_width_region_; i++)
        {
            int ix = man_x_ + i + (sum / 2);
            int iy = man_y_ - i + (sum - sum / 2);
            auto p = getPositionOnRender(ix, iy, man_x_, man_y_);
            p.x += x_;
            p.y += y_;
            if (!isOutLine(ix, iy))
            {
                int num = earth_layer_.data(ix, iy) / 2;
                const bool selectable = canSelect(ix, iy);
                const auto floorDraw = BattleSceneRenderMath::battleCursorFloorDraw(
                    need_change_earth_color_,
                    battle_cursor_->getMode() == BattleCursor::Action,
                    selectable,
                    haveEffect(ix, iy),
                    ix == select_x_ && iy == select_y_,
                    earth_texture != nullptr);
                if (floorDraw.shouldDraw && num > 0)
                {
                    TextureManager::getInstance()->renderTexture("smap", num, p.x, p.y, TextureManager::RenderInfo{ floorDraw.color });
                }
            }
        }
    }
    for (int sum = -view_sum_region_; sum <= view_sum_region_ + 15; sum++)
    {
        for (int i = -view_width_region_; i <= view_width_region_; i++)
        {
            int ix = man_x_ + i + (sum / 2);
            int iy = man_y_ - i + (sum - sum / 2);
            auto p = getPositionOnRender(ix, iy, man_x_, man_y_);
            p.x += x_;
            p.y += y_;
            if (!isOutLine(ix, iy))
            {
                int num = building_layer_.data(ix, iy) / 2;
                if (num > 0)
                {
                    TextureManager::getInstance()->renderTexture("smap", num, p.x, p.y);
                }
                auto r = role_layer_.data(ix, iy);
                if (r)
                {
                    std::string path = std::format("fight/fight{:03}", r->HeadID);
                    Color color = { 255, 255, 255, 255 };
                    uint8_t alpha = 255;
                    if (battle_cursor_->isInputOwner() && !acting_role_->isAuto())
                    {
                        color = { 128, 128, 128, 255 };
                        if (inEffect(acting_role_, r))
                        {
                            color = { 255, 255, 255, 255 };
                        }
                    }
                    int pic = calRolePic(r, r->ActType, r->ActFrame);
                    if (r->HP <= 0)
                    {
                        alpha = dead_alpha_;
                    }
                    TextureManager::getInstance()->renderTexture(path, pic, p.x, p.y, TextureManager::RenderInfo{ color, alpha });
                    renderExtraRoleInfo(r, p.x, p.y);
                }
                if (effect_id_ >= 0 && haveEffect(ix, iy))
                {
                    std::string path = std::format("eft/eft{:03}", effect_id_);
                    int dis = calDistance(acting_role_->X(), acting_role_->Y(), ix, iy);
                    num = effect_frame_ - dis + rand_.rand_int(3) - rand_.rand_int(3);
                    TextureManager::getInstance()->renderTexture(path, num, p.x, p.y, TextureManager::RenderInfo{ { 255, 255, 255, 255 }, 224 });
                }
            }
        }
    }
    Engine::getInstance()->renderTextureToMain("scene");

    if (semi_real_)
    {
        int h = Engine::getInstance()->getWindowHeight();
        TextureManager::getInstance()->renderTexture("title", 202, 200, h - 100);
        for (auto r : battle_roles_)
        {
            int x = 300 + r->Progress / 2;
            uint8_t alpha = 255;
            if (r->HP <= 0)
            {
                alpha = dead_alpha_;
            }
            TextureManager::getInstance()->renderTexture("head", r->HeadID, x, h - 100, TextureManager::RenderInfo{ { 255, 255, 255, 255 }, alpha, 0.25, 0.25 });
        }
    }

    if (result_ >= 0)
    {
        Engine::getInstance()->fillColor({ 0, 0, 0, 128 }, 0, 0, -1, -1);
    }

    //LOG("Battle scene drawn\n");
    Weather::getInstance()->draw();
}

bool BattleScene::onCancel()
{
    bool stopped{ };
    for (auto* role : battle_roles_)
    {
        if (role->Team == 0 && role->Auto == 1)
        {
            role->Auto = 0;
            stopped = true;
        }
    }
    return stopped;
}

void BattleScene::backRun()
{
}

//读取战斗信息，确定是选人物还是自动人物
UiTask<void> BattleScene::readBattleInfo(UiFlow& ui)
{
    man_x_ = COORD_COUNT / 2;
    man_y_ = COORD_COUNT / 2;

    if (network_)
    {
        // 网络处理
        unsigned int seed;
        int friends;
        std::vector<RoleSave> sandBoxRoles;
        network_->getResults(seed, friends, sandBoxRoles);
        rand_.set_seed(seed + 1);
        Save::getInstance()->resetRData(sandBoxRoles);
        //设置全部角色的位置层，避免今后出错
        for (auto r : Save::getInstance()->getRoles())
        {
            r->setRolePositionLayer(&role_layer_);
            r->Team = 2;    //先全部设置成不存在的阵营
            r->Auto = 1;
        }
        // 这里代码写的很差，不过先这样吧
        if (network_->isHost())
        {
            // friends_占据前几个
            for (int i = 0; i < friends; i++)
            {
                auto r = Save::getInstance()->getRole(i);
                setupRolePosition(r, 0, info_->TeamMateX[i], info_->TeamMateY[i]);
                friends_.push_back(r);
            }
            // 因为知道friends_大小，可得知几个敌人
            for (int i = 0; i < sandBoxRoles.size() - friends; i++)
            {
                auto r = Save::getInstance()->getRole(i + friends);
                setupRolePosition(r, 1, info_->EnemyX[i], info_->EnemyY[i]);
            }
        }
        else
        {
            // friends_占据后几个
            // 先对方
            for (int i = 0; i < sandBoxRoles.size() - friends; i++)
            {
                auto r = Save::getInstance()->getRole(i);
                // TeamMateX实际是对面的
                setupRolePosition(r, 1, info_->TeamMateX[i], info_->TeamMateY[i]);
            }
            // 然后是自己
            for (int i = 0; i < friends; i++)
            {
                int friend_idx = sandBoxRoles.size() - friends + i;
                auto r = Save::getInstance()->getRole(friend_idx);
                setupRolePosition(r, 0, info_->EnemyX[i], info_->EnemyY[i]);
                friends_.push_back(r);
            }
        }
    }
    else
    {
        // 正常战斗
        //设置全部角色的位置层，避免今后出错
        for (auto r : Save::getInstance()->getRoles())
        {
            r->setRolePositionLayer(&role_layer_);
            r->Team = 2;    //先全部设置成不存在的阵营
            r->Auto = 1;
            r->Dead = 0;
        }

        //首先设置位置和阵营，其他的后面统一处理
        //敌方
        for (int i = 0; i < BATTLE_ENEMY_COUNT; i++)
        {
            auto r = Save::getInstance()->getRole(info_->Enemy[i]);
            if (r)
            {
                battle_roles_.push_back(r);
                r->setPosition(info_->EnemyX[i], info_->EnemyY[i]);
                r->Team = 1;
                readFightFrame(r);
                r->FaceTowards = rand_.rand_int(4);
                man_x_ = r->X();
                man_y_ = r->Y();
            }
        }
        LOG("{}", battle_roles_.size());
        //判断是不是有自动战斗人物
        if (!extended_teammates_.empty())
        {
            // Use extended teammate info (supports up to 10 teammates)
            for (const auto& teammate_info : extended_teammates_)
            {
                auto r = Save::getInstance()->getRole(teammate_info.ID);
                if (r)
                {
                    friends_.push_back(r);
                    r->Auto = 2;    //由AI控制
                }
            }
        }
        else if (info_->AutoTeamMate[0] >= 0)
        {
            for (int i = 0; i < TEAMMATE_COUNT; i++)
            {
                auto r = Save::getInstance()->getRole(info_->AutoTeamMate[i]);
                if (r)
                {
                    friends_.push_back(r);
                    r->Auto = 2;    //由AI控制
                }
            }
        }
        else
        {
            auto team_menu = std::make_shared<TeamMenu>();
            team_menu->setMode(1);
            co_await team_menu->run(ui);
            friends_ = team_menu->getRoles();
        }
        //队友
        for (int i = 0; i < friends_.size(); i++)
        {
            auto r = friends_[i];
            if (r)
            {
                battle_roles_.push_back(r);
                // Use extended teammate positions if available, otherwise use BattleInfo positions
                if (!extended_teammates_.empty() && i < extended_teammates_.size())
                {
                    r->setPosition(extended_teammates_[i].X, extended_teammates_[i].Y);
                }
                else
                {
                    r->setPosition(info_->TeamMateX[i], info_->TeamMateY[i]);
                }
                r->Team = 0;
            }
        }
    }

    //视角转至第一个敌人
    if (battle_roles_.size() > 0)
    {
        man_x_ = battle_roles_[0]->X();
        man_y_ = battle_roles_[0]->Y();
    }
}

void BattleScene::setRoleInitState(Role* r)
{
    r->Acted = 0;
    r->ExpGot = 0;
    r->clearShowStrings();
    r->FightingFrame = 0;
    r->Moved = 0;
    r->AI_Action = -1;
    r->Show.Effect = -1;
    r->Show.BattleHurt = 0;
    r->Show.ProgressChange = 0;
    r->Progress = 0;
    r->ActType = -1;
    r->ActFrame = 0;

    GameUtil::limit2(r->HP, r->MaxHP / 10, r->MaxHP);
    GameUtil::limit2(r->MP, r->MaxMP / 10, r->MaxMP);

    // 对方==1 则 自动
    // Don't override Auto if it's already set to 2 (AI-controlled teammate)
    if (r->Auto != 2)
    {
        r->Auto = r->Team;
    }

    if (network_)
    {
        r->Competing = true;
        r->Networked = r->Team == 1;
        // Don't override Auto if it's already set to 2 (AI-controlled teammate)
        if (r->Auto != 2)
        {
            r->Auto = 0;
        }
    }

    if (network_ || r->Team == 1)
    {
        // 联网，或者敌方都有回复状态的优待
        r->PhysicalPower = (std::max)(r->PhysicalPower, 90);
        r->HP = r->MaxHP;
        r->MP = r->MaxMP;
        r->Poison = 0;
        r->HurtThisFrame = 0;
    }

    //读取动作帧数
    readFightFrame(r);

    setFaceTowardsNearest(r);
    //r->FaceTowards = RandomClassical::rand(4);  //没头苍蝇随意选择面向
}

void BattleScene::setFaceTowardsNearest(Role* r, bool in_effect /*= false*/)
{
    //寻找离自己最近的敌方，设置面向
    int min_distance = COORD_COUNT * COORD_COUNT;
    Role* r_near = nullptr;
    for (auto r1 : battle_roles_)
    {
        if (!in_effect && r->Team != r1->Team || in_effect && inEffect(r, r1))
        {
            int dis = calRoleDistance(r, r1);
            if (dis < min_distance)
            {
                r_near = r1;
                min_distance = dis;
            }
        }
    }
    if (r_near)
    {
        auto tw = calTowards(r->X(), r->Y(), r_near->X(), r_near->Y());
        if (tw != Towards_None)
        {
            r->FaceTowards = tw;
        }
    }
}

void BattleScene::readFightFrame(Role* r)
{
    if (r->FightFrame[0] >= 0)
    {
        return;
    }
    for (int i = 0; i < 5; i++)
    {
        r->FightFrame[i] = 0;
    }
    std::string text_group = std::format("fight/fight{:03}", r->HeadID);
    std::string frame_txt = TextureManager::getInstance()->getTextureGroup(text_group)->getFileContent("fightframe.txt");
    std::vector<int> frames;
    strfunc::findNumbers(frame_txt, &frames);
    for (int i = 0; i < frames.size() / 2; i++)
    {
        r->FightFrame[frames[i * 2]] = frames[i * 2 + 1];
    }
}

int BattleScene::resolveFightStyle(Role* r, int style) const
{
    if (!r)
    {
        return -1;
    }
    if (style >= 0 && style < kFightStyleCount && r->FightFrame[style] > 0)
    {
        return style;
    }
    if (style >= 0 && style < kFightStyleCount)
    {
        for (int fallback : kFightStyleFallbacks[style])
        {
            if (r->FightFrame[fallback] > 0)
            {
                return fallback;
            }
        }
    }
    return firstAvailableFightStyle(r);
}

void BattleScene::sortRoles()
{
    if (semi_real_ == 0)
    {
        std::sort(battle_roles_.begin(), battle_roles_.end(), [](Role* r1, Role* r2)
            {
                return std::make_tuple(r1->Speed, r1->ID, r1->X(), r1->Y()) > std::make_tuple(r2->Speed, r2->ID, r2->X(), r2->Y());
            });
    }
    else
    {
        std::sort(battle_roles_.begin(), battle_roles_.end(), [](Role* r1, Role* r2)
            {
                return std::make_tuple(r1->Progress, r1->ID, r1->X(), r2->Y()) > std::make_tuple(r2->Progress, r2->ID, r2->X(), r2->Y());
            });
    }
}

void BattleScene::resetRolesAct()
{
    for (auto r : battle_roles_)
    {
        r->Acted = 0;
        r->Moved = 0;
        r->ActType = -1;
        r->setPosition(r->X(), r->Y());
    }
}

int BattleScene::calMoveStep(Role* r)
{
    if (r->Moved)
    {
        return 0;
    }
    int speed = r->Speed;
    if (r->Equip0 >= 0)
    {
        auto i = Save::getInstance()->getItem(r->Equip0);
        speed += i->AddSpeed;
    }
    if (r->Equip1 >= 0)
    {
        auto i = Save::getInstance()->getItem(r->Equip1);
        speed += i->AddSpeed;
    }
    return speed / 15 + 1;
}

int BattleScene::calRolePic(Role* r, int style, int frame)
{
    if (style < 0 || style >= kFightStyleCount)
    {
        style = firstAvailableFightStyle(r);
        if (style >= 0)
        {
            return r->FightFrame[style] * r->FaceTowards;
        }
    }
    else
    {
        style = resolveFightStyle(r, style);
        if (style < 0)
        {
            return r->FaceTowards;
        }
        int total = 0;
        for (int i = 0; i < kFightStyleCount; i++)
        {
            if (i == style)
            {
                return total + r->FightFrame[style] * r->FaceTowards + frame;
            }
            total += r->FightFrame[i] * 4;
        }
    }
    return r->FaceTowards;
}

void BattleScene::calSelectLayer(int x, int y, int team, int mode, int step /*= 0*/)
{
    if (mode == 0)
    {
        select_layer_.setAll(-1);
        std::vector<Point> cal_stack;
        select_layer_.data(x, y) = step;
        cal_stack.push_back({ x, y });
        int count = 0;
        while (step >= 0)
        {
            std::vector<Point> cal_stack_next;
            auto check_next = [&](Point p1) -> void
            {
                //未计算过且可以走的格子参与下一步的计算
                if (select_layer_.data(p1.x, p1.y) == -1 && canWalk(p1.x, p1.y))
                {
                    select_layer_.data(p1.x, p1.y) = step - 1;
                    cal_stack_next.push_back(p1);
                    count++;
                }
            };
            for (auto p : cal_stack)
            {
                //检测是否在敌方身旁，视情况打开此选项
                if (!isNearEnemy(team, p.x, p.y) || (p.x == x && p.y == y))
                {
                    //检测4个相邻点
                    check_next({ p.x - 1, p.y });
                    check_next({ p.x + 1, p.y });
                    check_next({ p.x, p.y - 1 });
                    check_next({ p.x, p.y + 1 });
                }
                if (count >= COORD_COUNT * COORD_COUNT)
                {
                    break;
                }    //最多计算次数，避免死掉
            }
            if (cal_stack_next.size() == 0)
            {
                break;
            }    //无新的点，结束
            cal_stack = cal_stack_next;
            step--;
        }
    }
    else if (mode == 1)
    {
        for (int ix = 0; ix < COORD_COUNT; ix++)
        {
            for (int iy = 0; iy < COORD_COUNT; iy++)
            {
                select_layer_.data(ix, iy) = step - calDistance(ix, iy, x, y);
            }
        }
    }
    else if (mode == 2)
    {
        select_layer_.setAll(0);
    }
    else if (mode == 3)
    {
        for (int ix = 0; ix < COORD_COUNT; ix++)
        {
            for (int iy = 0; iy < COORD_COUNT; iy++)
            {
                int dx = abs(ix - x);
                int dy = abs(iy - y);
                if (dx == 0 && dy <= step || dy == 0 && dx <= step)
                {
                    select_layer_.data(ix, iy) = 0;
                }
                else
                {
                    select_layer_.data(ix, iy) = -1;
                }
            }
        }
        select_layer_.data(x, y) = -1;
    }
    else
    {
        select_layer_.setAll(-1);
        select_layer_.data(x, y) = 0;
    }
}

void BattleScene::calSelectLayer(Role* r, int mode, int step /*= 0*/)
{
    calSelectLayer(r->X(), r->Y(), r->Team, mode, step);
}

void BattleScene::calSelectLayerByMagic(int x, int y, int team, Magic* magic, int level_index)
{
    if (magic->AttackAreaType == 0 || magic->AttackAreaType == 3)
    {
        calSelectLayer(x, y, team, 1, magic->SelectDistance);
    }
    else if (magic->AttackAreaType == 1)
    {
        calSelectLayer(x, y, team, 3, magic->SelectDistance);
    }
    else
    {
        calSelectLayer(x, y, team, 4);
    }
}

void BattleScene::calEffectLayer(int x, int y, int select_x, int select_y, Magic* m /*= nullptr*/, int level_index /*= 0*/)
{
    effect_layer_.setAll(-1);

    //若未指定武学，则认为只选择一个点
    if (m == nullptr || m->AttackAreaType == 0)
    {
        effect_layer_.data(select_x, select_y) = 0;
        return;
    }

    //此处比较累赘，就这样吧
    if (m->AttackAreaType == 1)
    {
        int tw = calTowards(x, y, select_x, select_y);
        int dis = m->SelectDistance;
        for (int ix = x - dis; ix <= x + dis; ix++)
        {
            for (int iy = y - dis; iy <= y + dis; iy++)
            {
                if (!isOutLine(ix, iy) && (x == ix || y == iy) && calTowards(x, y, ix, iy) == tw)
                {
                    effect_layer_.data(ix, iy) = 0;
                }
            }
        }
    }
    else if (m->AttackAreaType == 2)
    {
        int dis = m->SelectDistance;
        for (int ix = x - dis; ix <= x + dis; ix++)
        {
            for (int iy = y - dis; iy <= y + dis; iy++)
            {
                if (!isOutLine(ix, iy) && (x == ix || y == iy))
                {
                    effect_layer_.data(ix, iy) = 0;
                }
            }
        }
    }
    else if (m->AttackAreaType == 3)
    {
        int dis = m->AttackDistance;
        for (int ix = select_x - dis; ix <= select_x + dis; ix++)
        {
            for (int iy = select_y - dis; iy <= select_y + dis; iy++)
            {
                if (!isOutLine(ix, iy))
                {
                    effect_layer_.data(ix, iy) = 0;
                }
            }
        }
    }
}

bool BattleScene::inEffect(Role* r1, Role* r2)
{
    if (haveEffect(r2->X(), r2->Y()))
    {
        if (r1->ActTeam == 0 && r1->Team == r2->Team)
        {
            return true;
        }
        else if (r1->ActTeam != 0 && r1->Team != r2->Team)
        {
            return true;
        }
    }
    return false;
}

bool BattleScene::canSelect(int x, int y)
{
    return (!isOutLine(x, y) && select_layer_.data(x, y) >= 0);
}

void BattleScene::walk(Role* r, int x, int y, Towards t)
{
    if (canWalk(x, y))
    {
        r->setPosition(x, y);
    }
}

bool BattleScene::canWalk(int x, int y)
{
    if (isOutLine(x, y) || isBuilding(x, y) || isWater(x, y) || isRole(x, y))
    {
        return false;
    }
    else
    {
        return true;
    }
}

bool BattleScene::isBuilding(int x, int y)
{
    return building_layer_.data(x, y) > 0;
}

bool BattleScene::isWater(int x, int y)
{
    int num = earth_layer_.data(x, y) / 2;
    if (num >= 179 && num <= 181 || num == 261 || num == 511 || num >= 662 && num <= 665 || num == 674)
    {
        return true;
    }
    return false;
}

bool BattleScene::isRole(int x, int y)
{
    return role_layer_.data(x, y);
}

bool BattleScene::isOutScreen(int x, int y)
{
    return (abs(man_x_ - x) >= 16 || abs(man_y_ - y) >= 20);
}

bool BattleScene::isNearEnemy(int team, int x, int y)
{
    for (auto r1 : battle_roles_)
    {
        if (team != r1->Team && calDistance(r1->X(), r1->Y(), x, y) <= 1)
        {
            return true;
        }
    }
    return false;
}

void BattleScene::calDistanceLayer(int x, int y, MapSquareInt& distance_layer, int max_step)
{
    distance_layer.setAll(max_step + 1);
    std::vector<Point> cal_stack;
    distance_layer.data(x, y) = 0;
    cal_stack.push_back({ x, y });
    int count = 0;
    int step = 0;
    while (step <= 64)
    {
        std::vector<Point> cal_stack_next;
        auto check_next = [&](Point p1) -> void
        {
            if (p1.x < 0 || p1.x >= SUBMAP_COORD_COUNT || p1.y < 0 || p1.y >= SUBMAP_COORD_COUNT) {
                return;
            }
            //未计算过且可以走的格子参与下一步的计算
            if (distance_layer.data(p1.x, p1.y) == max_step + 1 && canWalk(p1.x, p1.y))
            {
                distance_layer.data(p1.x, p1.y) = step + 1;
                cal_stack_next.push_back(p1);
                count++;
            }
        };
        for (auto p : cal_stack)
        {
            distance_layer.data(p.x, p.y) = step;
            check_next({ p.x - 1, p.y });
            check_next({ p.x + 1, p.y });
            check_next({ p.x, p.y - 1 });
            check_next({ p.x, p.y + 1 });
            if (count >= distance_layer.squareSize())
            {
                break;
            }    //最多计算次数，避免死掉
        }
        if (cal_stack_next.size() == 0) { break; }    //无新的点，结束
        cal_stack = cal_stack_next;
        step++;
    }
}

Role* BattleScene::getSelectedRole()
{
    return role_layer_.data(select_x_, select_y_);
}

UiTask<void> BattleScene::action(UiFlow& ui, Role* r)
{
    if (network_ && r->Team == 1)
    {
        // 网络连接，并且是对方行动
        // 获取对方行动
        co_await receiveAction(ui, r);
        if (completed_)
        {
            co_return;
        }
        battle_menu_->setResult(r->Network_Action);
    }
    else
    {
        // 己方行动
        battle_menu_->setRole(r);
        co_await battle_menu_->run(ui);
    }

    r->Network_Action = battle_menu_->getResult();
    std::string str = battle_menu_->getResultString();

    //这里如果用整型表示返回，添加新项就太复杂了
    if (str == "移動")
    {
        co_await actMove(ui, r);
    }
    else if (str == "武學")
    {
        co_await actUseMagic(ui, r);
    }
    else if (str == "用毒")
    {
        co_await actUsePoison(ui, r);
    }
    else if (str == "解毒")
    {
        co_await actDetoxification(ui, r);
    }
    else if (str == "醫療")
    {
        co_await actMedicine(ui, r);
    }
    else if (str == "暗器")
    {
        co_await actUseHiddenWeapon(ui, r);
    }
    else if (str == "藥品")
    {
        co_await actUseDrug(ui, r);
    }
    else
    {
        if (str == "等待")
        {
            actWait(r);
        }
        else if (str == "狀態")
        {
            co_await actStatus(ui, r);
        }
        else if (str == "自動")
        {
            actAuto(r);
            r->Network_Action = -1;
        }
        else if (str == "結束")
        {
            actRest(r);
        }
        co_await commitAction(r);
    }

    // 播放完动画，清空显示
    // 需要手动清理一下其他人的显示效果
    for (auto r : battle_roles_)
    {
        r->Show.clear();
    }
}

// 選擇並套用行動後，先同步對手，再播放畫面；每次行動只提交一次。
UiTask<void> BattleScene::commitAction(Role* r)
{
    if (r->Acted)
    {
        battle_menu_->setStartItem(0);
    }
    if (network_ && r->Team == 0)
    {
        co_await sendAction(r);
    }
}

UiTask<void> BattleScene::actMove(UiFlow& ui, Role* r)
{
    int step = calMoveStep(r);
    calSelectLayer(r, 0, step);
    battle_cursor_->setRoleAndMagic(r);
    battle_cursor_->setMode(BattleCursor::Move);
    if (co_await battle_cursor_->run(ui) == 0)
    {
        r->PhysicalPower = GameUtil::limit(r->PhysicalPower - 2, 0, Role::getMaxValue()->PhysicalPower);
        r->setPrevPosition(r->X(), r->Y());
        r->Network_MoveX = select_x_;
        r->Network_MoveY = select_y_;
        r->ExpGot += 1;
        r->Moved = 1;
        co_await commitAction(r);
        co_await moveAnimation(ui, r, select_x_, select_y_);
    }
    else
    {
        co_await commitAction(r);
    }
}

UiTask<void> BattleScene::actUseMagic(UiFlow& ui, Role* r)
{
    auto magic_menu = std::make_shared<BattleMagicMenu>();
    while (true)
    {
        Magic* magic = nullptr;
        if (r->Networked)
        {
            magic = r->Network_Magic;
        }
        else
        {
            magic_menu->setStartItem(r->SelectedMagic);
            if (r->isAuto())
            {
                magic = r->AI_Magic;
                r->SelectedMagic = r->getMagicOfRoleIndex(magic);
            }
            else
            {
                magic_menu->setRole(r);
                co_await ui.choose(*magic_menu);
                magic = magic_menu->getMagic();
                r->SelectedMagic = magic_menu->getResult();
            }
        }
        if (magic == nullptr)
        {
            break;
        }    //可能是退出游戏，或者是没有选武功
        r->ActTeam = 1;
        //level_index表示从0到9，而level从0到999
        int level_index = r->getMagicLevelIndex(magic->ID);
        calSelectLayerByMagic(r->X(), r->Y(), r->Team, magic, level_index);
        //选择目标
        battle_cursor_->setMode(BattleCursor::Action);
        battle_cursor_->setRoleAndMagic(r, magic, level_index);
        int selected = co_await battle_cursor_->run(ui);
        //取消选择目标则重新进入选武功
        if (selected < 0)
        {
            continue;
        }
        else
        {
            r->Network_ActionX = select_x_;
            r->Network_ActionY = select_y_;
            r->Network_Magic = magic;
            co_await actUseMagicSub(ui, r, magic);
            co_return;
        }
    }
    co_await commitAction(r);
}

UiTask<void> BattleScene::actUseMagicSub(UiFlow& ui, Role* r, Magic* magic)
{
    // 每次攻击，每个人的文字动画数据
    std::vector<std::vector<Role::ActionShowInfo>> multi_shows;

    for (int i = 0; i <= GameUtil::sign(r->AttackTwice); i++)
    {
        int level_index = r->getMagicLevelIndex(magic->ID);
        //计算伤害
        r->PhysicalPower = GameUtil::limit(r->PhysicalPower - 3, 0, Role::getMaxValue()->PhysicalPower);
        r->MP = GameUtil::limit(r->MP - magic->calNeedMP(level_index), 0, r->MaxMP);
        calMagiclHurtAllEnemies(r, magic);

        // 做显示部分，由于多次攻击，并且数据动画分离，需要分开保存显示信息
        multi_shows.emplace_back();
        for (auto r : battle_roles_)
        {
            if (r->Show.BattleHurt != 0)
            {
                if (magic->HurtType == 0)
                {
                    r->addShowString(std::format("-{}", r->Show.BattleHurt), { 255, 20, 20, 255 });
                }
                else if (magic->HurtType == 1)
                {
                    r->addShowString(std::format("-{}", r->Show.BattleHurt), { 160, 32, 240, 255 });
                    // 吸内力不做渐变显示，麻烦
                    r->Show.BattleHurt = 0;
                }
            }
            multi_shows.back().push_back(r->Show);
            r->Show.clear();
        }

        //武学等级增加 — deprecated in chess mod
        auto index = r->getMagicOfRoleIndex(magic);
        LOG("{} {} used\n", r->Name, magic->Name);
    }
    r->Acted = 1;

    co_await commitAction(r);
    for (const auto& shows : multi_shows)
    {
        co_await showMagicName(ui, magic->Name);
        co_await useMagicAnimation(ui, r, magic);
        std::vector<std::pair<int&, int>> animated_changes;
        for (int j = 0; j < shows.size(); ++j)
        {
            battle_roles_[j]->Show = shows[j];
            animated_changes.emplace_back(battle_roles_[j]->HP, -battle_roles_[j]->Show.BattleHurt);
            animated_changes.emplace_back(battle_roles_[j]->Progress, battle_roles_[j]->Show.ProgressChange);
        }
        co_await showNumberAnimation(ui, 2, true, animated_changes);
    }
}

UiTask<void> BattleScene::actUsePoison(UiFlow& ui, Role* r)
{
    calSelectLayer(r, 1, calActionStep(r->UsePoison));
    battle_cursor_->setMode(BattleCursor::Action);
    battle_cursor_->setRoleAndMagic(r);
    r->ActTeam = 1;
    int selected = co_await battle_cursor_->run(ui);
    if (selected >= 0)
    {
        r->Network_ActionX = select_x_;
        r->Network_ActionY = select_y_;
        auto r2 = getSelectedRole();
        if (r2)
        {
            int v = r->usePoison(r2);
            r2->addShowString(std::format("{:+}", v), { 20, 255, 20, 255 });
            r->ExpGot += v;
        }
        r->PhysicalPower = GameUtil::limit(r->PhysicalPower - 3, 0, Role::getMaxValue()->PhysicalPower);
        r->Acted = 1;
        co_await commitAction(r);
        co_await actionAnimation(ui, r, 0, 30);
        co_await showNumberAnimation(ui);
    }
    else
    {
        co_await commitAction(r);
    }
}

UiTask<void> BattleScene::actDetoxification(UiFlow& ui, Role* r)
{
    calSelectLayer(r, 1, calActionStep(r->Detoxification));
    battle_cursor_->setMode(BattleCursor::Action);
    battle_cursor_->setRoleAndMagic(r);
    r->ActTeam = 0;
    int selected = co_await battle_cursor_->run(ui);
    if (selected >= 0)
    {
        r->Network_ActionX = select_x_;
        r->Network_ActionY = select_y_;
        auto r2 = getSelectedRole();
        if (r2)
        {
            int v = r->detoxification(r2);
            r2->addShowString(std::format("-{}", -v), { 20, 200, 255, 255 });
            r->ExpGot += v;
        }
        r->PhysicalPower = GameUtil::limit(r->PhysicalPower - 5, 0, Role::getMaxValue()->PhysicalPower);
        r->Acted = 1;
        co_await commitAction(r);
        co_await actionAnimation(ui, r, 0, 36);
        co_await showNumberAnimation(ui);
    }
    else
    {
        co_await commitAction(r);
    }
}

UiTask<void> BattleScene::actMedicine(UiFlow& ui, Role* r)
{
    calSelectLayer(r, 1, calActionStep(r->Medicine));
    battle_cursor_->setMode(BattleCursor::Action);
    battle_cursor_->setRoleAndMagic(r);
    r->ActTeam = 0;
    int selected = co_await battle_cursor_->run(ui);
    if (selected >= 0)
    {
        r->Network_ActionX = select_x_;
        r->Network_ActionY = select_y_;
        auto r2 = getSelectedRole();
        if (r2)
        {
            int v = r->medicine(r2);
            r2->addShowString(std::format("-{}", abs(v)), { 255, 255, 200, 255 });
            r->ExpGot += v;
        }
        r->PhysicalPower = GameUtil::limit(r->PhysicalPower - 5, 0, Role::getMaxValue()->PhysicalPower);
        r->Acted = 1;
        co_await commitAction(r);
        co_await actionAnimation(ui, r, 0, 0);
        co_await showNumberAnimation(ui);
    }
    else
    {
        co_await commitAction(r);
    }
}

UiTask<void> BattleScene::actUseHiddenWeapon(UiFlow& ui, Role* r)
{
    // 网络交流，不管物品
    auto item_menu = std::make_shared<BattleItemMenu>();
    item_menu->setRole(r);
    item_menu->setForceItemType({ 4 });
    item_menu->setPosition(300, 0);
    co_await item_menu->run(ui);
    auto item = item_menu->getCurrentItem();
    if (item)
    {
        calSelectLayer(r, 1, calActionStep(r->HiddenWeapon));
        battle_cursor_->setMode(BattleCursor::Action);
        battle_cursor_->setRoleAndMagic(r);
        r->ActTeam = 1;
        int selected = co_await battle_cursor_->run(ui);
        if (selected >= 0)
        {
            auto r2 = getSelectedRole();
            int v = 0;
            if (r2)
            {
                v = calHiddenWeaponHurt(r, r2, item);
                r2->Show.BattleHurt = v;
                r2->addShowString(std::format("-{}", v), { 255, 20, 20, 255 });
            }
            r->PhysicalPower = GameUtil::limit(r->PhysicalPower - 5, 0, Role::getMaxValue()->PhysicalPower);
            item_menu->addItem(item, -1);
            r->ExpGot += v;
            r->Acted = 1;
            co_await commitAction(r);
            co_await showMagicName(ui, item->Name);
            co_await actionAnimation(ui, r, 0, item->HiddenWeaponEffectID);
            std::vector<std::pair<int&, int>> animated_changes;
            if (r2)
            {
                animated_changes.emplace_back(r2->HP, -r2->Show.BattleHurt);
            }
            co_await showNumberAnimation(ui, 2, true, animated_changes);
        }
        else
        {
            co_await commitAction(r);
        }
    }
    else
    {
        co_await commitAction(r);
    }
}

UiTask<void> BattleScene::actUseDrug(UiFlow& ui, Role* r)
{
    // 网络交流，不管物品
    auto item_menu = std::make_shared<BattleItemMenu>();
    item_menu->setForceItemType({ 3 });
    item_menu->setRole(r);
    item_menu->setPosition(300, 0);
    co_await item_menu->run(ui);
    auto item = item_menu->getCurrentItem();
    if (item)
    {
        Role r0 = *r;
        r->useItem(item);
        item_menu->addItem(item, -1);
        r->Acted = 1;
        co_await commitAction(r);
        auto df = std::make_shared<ShowRoleDifference>(&r0, r);
        df->setText(std::format("{}服用{}", r->Name, item->Name));
        df->setShowHead(false);
        df->setPosition(250, 220);
        df->setStayFrame(40);
        co_await ui.choose(*df);
    }
    else
    {
        co_await commitAction(r);
    }
}

void BattleScene::actWait(Role* r)
{
    //等待，将自己插入到最后一个没行动的人的后面
    for (int i = 1; i < battle_roles_.size(); i++)
    {
        if (battle_roles_[i]->Acted == 0)
        {
            battle_roles_.erase(battle_roles_.begin());
            battle_roles_.insert(battle_roles_.begin() + i, r);
        }
    }
}

UiTask<void> BattleScene::actStatus(UiFlow& ui, Role* r)
{
    head_self_->setVisible(false);
    battle_cursor_->getHead()->setVisible(false);
    battle_cursor_->getUIStatus()->setVisible(true);

    calSelectLayer(r, 2, 0);
    battle_cursor_->setRoleAndMagic(r);
    battle_cursor_->setMode(BattleCursor::Check);
    co_await battle_cursor_->run(ui);

    head_self_->setVisible(true);
    battle_cursor_->getHead()->setVisible(true);
    battle_cursor_->getUIStatus()->setVisible(false);
}

void BattleScene::actAuto(Role* r)
{
    for (auto r : battle_roles_)
    {
        r->Auto = 1;
    }
}

void BattleScene::actRest(Role* r)
{
    r->PhysicalPower = GameUtil::limit(r->PhysicalPower + 5, 0, Role::getMaxValue()->PhysicalPower);
    r->HP = GameUtil::limit(r->HP + 0.05 * r->MaxHP, 0, r->MaxHP);
    r->MP = GameUtil::limit(r->MP + 0.05 * r->MaxMP, 0, r->MaxMP);
    r->Acted = 1;
}

UiTask<void> BattleScene::moveAnimation(UiFlow& ui, Role* r, int x, int y)
{
    //从目标往回找确定路线
    std::vector<Point> way;
    auto check_next = [&](Point p1, int step) -> bool
    {
        if (canSelect(p1.x, p1.y) && select_layer_.data(p1.x, p1.y) == step)
        {
            way.push_back(p1);
            return true;
        }
        return false;
    };

    way.push_back({ x, y });
    for (int i = select_layer_.data(x, y); i < select_layer_.data(r->X(), r->Y()); i++)
    {
        int x1 = way.back().x, y1 = way.back().y;
        if (check_next({ x1 - 1, y1 }, i + 1))
        {
            continue;
        }
        if (check_next({ x1 + 1, y1 }, i + 1))
        {
            continue;
        }
        if (check_next({ x1, y1 - 1 }, i + 1))
        {
            continue;
        }
        if (check_next({ x1, y1 + 1 }, i + 1))
        {
            continue;
        }
    }

    for (int i = way.size() - 2; i >= 0; i--)
    {
        if (completed_)
        {
            break;
        }
        r->FaceTowards = calTowards(r->X(), r->Y(), way[i].x, way[i].y);
        r->setPosition(way[i].x, way[i].y);
        //setPosition(r->X(), r->Y());
        co_await waitAnimationFrames(ui, 2);
    }
    r->setPosition(x, y);
    r->Moved = 1;
    select_layer_.setAll(-1);
}

//使用武学动画
UiTask<void> BattleScene::useMagicAnimation(UiFlow& ui, Role* r, Magic* m)
{
    if (r && m)
    {
        Audio::getInstance()->playASound(m->SoundID);    //这里播放音效严格说不正确，不管了
        co_await actionAnimation(ui, r, m->MagicType, m->EffectID, r->Attack / 20);
    }
}

UiTask<void> BattleScene::actionAnimation(UiFlow& ui, Role* r, int style, int effect_id, int shake /*= 0*/)
{
    if (r->X() != select_x_ || r->Y() != select_y_)
    {
        r->FaceTowards = calTowards(r->X(), r->Y(), select_x_, select_y_);
    }
    if (r->isAuto())
    {
        //自动的情況下面向一个敌人，否则看着很奇怪
        setFaceTowardsNearest(r, true);
    }
    int frame_style = resolveFightStyle(r, style);
    auto frame_count = (frame_style >= 0) ? r->FightFrame[frame_style] : 0;
    if (frame_count <= 0)
    {
        frame_count = 1;
    }
    r->ActType = style;
    //Audio::getInstance()->playASound(style);

    effect_id_ = effect_id;
    auto path = std::format("eft/eft{:03}", effect_id_);
    auto effect_count = TextureManager::getInstance()->getTextureGroupCount(path);
    //由近到远的动画效果
    int min_dis = 9999;
    int max_dis = 0;
    for (int ix = 0; ix < COORD_COUNT; ix++)
    {
        for (int iy = 0; iy < COORD_COUNT; iy++)
        {
            if (haveEffect(ix, iy))
            {
                int dis = calDistance(r->X(), r->Y(), ix, iy);
                min_dis = (std::min)(min_dis, dis);
                max_dis = (std::max)(max_dis, dis);
            }
        }
    }

    // 动作做到一半时，显示特效
    int cycles = frame_count / 2 + effect_count + max_dis - min_dis + 1;
    r->ActFrame = 0;
    for (int i = 0; i < cycles; i++)
    {
        r->ActFrame++;
        if (r->ActFrame >= frame_count)
        {
            r->ActFrame = frame_count - 1;
        }
        // 如果有特效动画，抬手1帧后运行
        if (r->ActFrame == 1)
        {
            Audio::getInstance()->playASound(r->ActType);
            if (r->Show.Effect != -1 || !r->Show.ShowStrings.empty())
            {
                co_await showNumberAnimation(ui, 2, false);
                r->Show.clear();
                //r->ActFrame = 0;
                continue;
            }
        }
        if (i >= frame_count / 2)
        {
            if (i == frame_count / 2)
            {
                Audio::getInstance()->playESound(effect_id);
            }

            effect_frame_ = i - frame_count / 2 - min_dis;
            if (shake > 0)
            {
                x_ = rand_.rand_int(shake) - rand_.rand_int(shake);
                y_ = rand_.rand_int(shake) - rand_.rand_int(shake);
                //Engine::getInstance()->setWindowPosition(x0 + x_ * 10, y0 + y_ * 10);
            }
            effect_frame_++;
        }
        if (completed_)
        {
            break;
        }
        co_await waitAnimationFrames(ui, animation_delay_);
    }

    //r->ActFrame = 0;
    //r->ActType = -1;
    //人物停留在最后一帧
    effect_frame_ = 0;
    effect_id_ = -1;
    x_ = 0;
    y_ = 0;
}

//r1使用武功magic攻击r2的伤害，结果为一正数
int BattleScene::calMagicHurt(Role* r1, Role* r2, Magic* magic, int dis)
{
    int level_index = Save::getInstance()->getRoleLearnedMagicLevelIndex(r1, magic);
    level_index = magic->calMaxLevelIndexByMP(r1->MP, level_index);
    if (magic->HurtType == 0)
    {
        if (r1->MP <= 10)
        {
            return 1 + rand_.rand_int(10);
        }
        int attack = r1->Attack + r1->getMagicPower(magic) / 3;
        int defence = r2->Defence;

        //装备的效果
        if (r1->Equip0 >= 0)
        {
            auto i = Save::getInstance()->getItem(r1->Equip0);
            attack += i->AddAttack;
        }
        if (r1->Equip1 >= 0)
        {
            auto i = Save::getInstance()->getItem(r1->Equip1);
            attack += i->AddAttack;
        }
        if (r2->Equip0 >= 0)
        {
            auto i = Save::getInstance()->getItem(r2->Equip0);
            defence += i->AddDefence;
        }
        if (r2->Equip1 >= 0)
        {
            auto i = Save::getInstance()->getItem(r2->Equip1);
            defence += i->AddDefence;
        }

        int v = attack - defence;
        //距离衰减
        if (dis == -1)
        {
            dis = calRoleDistance(r1, r2);
        }
        if (dis > 1)
        {
            v /= exp((dis - 1) / 10.0);
        }
        v += rand_.rand_int(10) - rand_.rand_int(10);
        if (v < 10)
        {
            v = 1 + rand_.rand_int(10);
        }
        //v = 999;  //测试用
        return v;
    }
    else if (magic->HurtType == 1)
    {
        int v = magic->HurtMP;
        v += rand_.rand_int(10) - rand_.rand_int(10);
        if (v < 10)
        {
            v = 1 + rand_.rand_int(10);
        }
        return v;
    }
    return 0;
}

//计算全部人物的伤害
int BattleScene::calMagiclHurtAllEnemies(Role* r, Magic* m, bool simulation)
{
    int total = 0;
    for (auto r2 : battle_roles_)
    {
        //非我方且被击中（即所在位置的效果层非负）
        if (r2->Team != r->Team && haveEffect(r2->X(), r2->Y()))
        {
            int hurt = calMagicHurt(r, r2, m);
            if (!simulation)
            {
                r2->Show.BattleHurt = hurt;
                if (m->HurtType == 0)
                {
                    auto temp = GameUtil::limit(r2->Show.BattleHurt, -(r2->MaxHP - r2->HP), r2->HP);
                    r->ExpGot += temp;
                    if (r2->HP == temp)
                    {
                        r->ExpGot += temp / 2;
                    }
                    r2->Show.ProgressChange = -hurt / 5;
                }
                else if (m->HurtType == 1)
                {
                    int prevMP = r2->MP;
                    r2->MP = GameUtil::limit(r2->MP - hurt, 0, r2->MaxMP);
                    r->MP = GameUtil::limit(r->MP + hurt, 0, r->MaxMP);
                    int hurt1 = prevMP - r2->MP;
                    r->ExpGot += hurt1 / 2;
                }
            }
            else
            {
                //这里是计算ai分数
                if (r->AttackTwice)
                {
                    hurt *= 2;
                }
                if (m->HurtType == 0)
                {
                    if (hurt >= r2->HP)
                    {
                        hurt = 1.25 * r2->HP;
                    }
                }
                else if (m->HurtType == 1)
                {
                    hurt /= 5;
                }
            }
            total += hurt;
        }
    }
    return total;
}

//返回值为一正数
int BattleScene::calHiddenWeaponHurt(Role* r1, Role* r2, Item* item, int dis)
{
    int v = r1->HiddenWeapon - item->AddHP;
    v += rand_.rand_int(10) - rand_.rand_int(10);
    if (dis == -1)
    {
        dis = calRoleDistance(r1, r2);
    }
    v = v / exp((dis - 1) / 10);
    if (v < 1)
    {
        v = 1;
    }
    return v;
}

UiTask<void> BattleScene::showMagicName(UiFlow& ui, std::string name)
{
    auto magic_name = std::make_shared<DismissibleTextBox>();
    magic_name->setText(name);
    int x = Engine::getInstance()->getUIWidth() / 2 - Font::getTextDrawSize(name) * 10 / 2 - 10;
    magic_name->setPosition(x, 150);
    magic_name->setFontSize(20);
    magic_name->setStayFrame(40);
    co_await ui.choose(*magic_name);
}

//显示数字，同时显示打退进度条
// delay: 延迟，默认2
// floating: 数字是否漂浮
// std::vector<std::pair<int&, int>> 渐变
// first为渐变对象，second为渐变数值
UiTask<void> BattleScene::showNumberAnimation(UiFlow& ui, int delay, bool floating, const std::vector<std::pair<int&, int>>& animated_changes)
{
    //判断是否有需要显示的数字
    bool need_show = false;
    int single_loop_frames = 15;
    for (auto r : battle_roles_)
    {
        if (!animated_changes.empty() || !r->Show.ShowStrings.empty())
        {
            need_show = true;
        }
        if (r->Show.Effect != -1)
        {
            need_show = true;
            auto path = std::format("eft/eft{:03}", r->Show.Effect);
            auto effect_count = TextureManager::getInstance()->getTextureGroupCount(path);
            single_loop_frames = (std::max)(single_loop_frames, effect_count);
        }
    }
    if (!need_show)
    {
        co_return;
    }
    int total_frames = single_loop_frames * delay;

    class BattleNumbers : public Widget
    {
    public:
        BattleNumbers(UiFlow& ui, BattleScene& scene, int totalFrames, bool floating,
                      const std::vector<std::pair<int&, int>>& changes) : ui_(ui),
                                                                          scene_(scene),
                                                                          totalFrames_(totalFrames),
                                                                          floating_(floating),
                                                                          changes_(changes)
        {
        }

        void drawTopmostOverlay() override
        {
            if (!ui_.ownsInput(scene_))
            {
                return;
            }
            for (auto r : scene_.battle_roles_)
            {
                auto p = scene_.getPositionOnWindow(r->X(), r->Y(), scene_.man_x_, scene_.man_y_);
                if (r->Show.Effect != -1)
                {
                    auto path = std::format("eft/eft{:03}", r->Show.Effect);
                    TextureManager::getInstance()->renderTexture(path, frame, p.x, p.y, TextureManager::RenderInfo{ { 255, 255, 255, 255 }, 224 });
                }
                if (!r->Show.ShowStrings.empty())
                {
                    int y_pos = -75;
                    for (int i_show = 0; i_show < r->Show.ShowStrings.size(); i_show++)
                    {
                        auto& show_string = r->Show.ShowStrings[i_show];
                        int x = p.x - show_string.Size * show_string.Text.size() / 4;
                        int y = p.y - frame * 2 + y_pos;
                        if (!floating_)
                        {
                            y = p.y - totalFrames_ + y_pos;
                        }
                        Font::getInstance()->draw(show_string.Text, show_string.Size, x, y, *(Color*)&show_string.Color, 255 - 255 / totalFrames_ * frame);
                        y_pos += show_string.Size + 2;
                    }
                }
            }
            for (auto& change : changes_)
            {
                change.first += change.second / totalFrames_;
            }
        }

        int frame{ };

    private:
        UiFlow& ui_;
        BattleScene& scene_;
        int totalFrames_;
        bool floating_;
        const std::vector<std::pair<int&, int>>& changes_;
    };

    BattleNumbers numbers(ui, *this, total_frames, floating, animated_changes);
    auto screen = ui.openWithoutInput(numbers);
    for (int i_frame = 0; i_frame < single_loop_frames && !completed_; ++i_frame)
    {
        numbers.frame = i_frame;
        co_await waitAnimationFrames(ui, delay);
    }

    // 渐变不能被整除，所以加回来，再重新算
    for (auto& change : animated_changes)
    {
        change.first += change.second - total_frames * (change.second / total_frames);
    }
}

void BattleScene::renderExtraRoleInfo(Role* r, int x, int y)
{
    if (r == nullptr)
    {
        return;
    }
    // 画个血条
    Color outline_color = { 0, 0, 0, 128 };
    Color background_color = { 0, 255, 0, 128 };    // 我方绿色
    Color shadow_color = { 64, 64, 64, 128 };       // 背景阴影 (max HP bar)
    if (r->Team == 1)
    {
        // 敌方红色
        background_color = { 255, 0, 0, 128 };
    }

    // Fixed HP bar width - always 24 pixels
    int hp_max_w = 24;
    int hp_x = x - hp_max_w / 2;
    int hp_y = y - 60;
    int hp_h = 3;
    double perc = ((double)r->HP / r->MaxHP);
    if (perc < 0)
    {
        perc = 0;
    }

    double alpha = 1;
    if (r->HP <= 0)
    {
        alpha = dead_alpha_ / 255.0;
    }

    // Draw full background bar (max HP) - always full width
    Rect r_bg = { hp_x, hp_y, hp_max_w, hp_h };
    Engine::getInstance()->renderSquareTexture(&r_bg, shadow_color, 128 * alpha);

    // Draw current HP bar on top (percentage of max)
    Rect r1 = { hp_x, hp_y, int(perc * hp_max_w), hp_h };
    Engine::getInstance()->renderSquareTexture(&r1, background_color, 192 * alpha);

    // Draw outline
    Rect r0 = { hp_x, hp_y, hp_max_w, hp_h };
    Engine::getInstance()->renderSquareTexture(&r0, outline_color, 128 * alpha);

    //Engine::getInstance()->fillColor(background_color, hp_x, hp_y, perc * hp_max_w, hp_h);
    // 严禁吐槽，画框框
    //Engine::getInstance()->fillColor(outline_color, hp_x, hp_y, hp_max_w, 1);
    //Engine::getInstance()->fillColor(outline_color, hp_x, hp_y + hp_h, hp_max_w, 1);
    //Engine::getInstance()->fillColor(outline_color, hp_x, hp_y, 1, hp_h);
    //Engine::getInstance()->fillColor(outline_color, hp_x + hp_max_w, hp_y, 1, hp_h);
}

UiTask<void> BattleScene::clearDead(UiFlow& ui)
{
    //判断是否有人应退场
    bool found_dead = false;
    for (auto r : battle_roles_)
    {
        if (r->HP <= 0)
        {
            found_dead = true;
            break;
        }
    }
    if (!found_dead)
    {
        co_return;
    }

    //退场动画，清理人物
    while (dead_alpha_ > 0)
    {
        dead_alpha_ -= 25;
        if (dead_alpha_ < 0)
        {
            dead_alpha_ = 0;
        }
        co_await waitAnimationFrames(ui, animation_delay_);
    }
    dead_alpha_ = 255;

    std::vector<Role*> alive;
    for (auto r : battle_roles_)
    {
        if (r->HP > 0)
        {
            alive.push_back(r);
        }
        else
        {
            r->setPosition(-1, -1);
            r->HP = 10;
        }
    }
    battle_roles_ = alive;
}

//中毒的效果
void BattleScene::poisonEffect(Role* r)
{
    if (r)
    {
        //抗毒高者会自动解毒
        r->Poison -= r->AntiPoison;
        GameUtil::limit2(r->Poison, 0, Role::getMaxValue()->Poison);
        r->HP -= r->Poison / 3;
        //最低扣到1点
        if (r->HP < 1)
        {
            r->HP = 1;
        }
    }
}

int BattleScene::getTeamMateCount(int team)
{
    int count = 0;
    for (auto r : battle_roles_)
    {
        if (r->Team == team && !r->Dead)
        {
            count++;
        }
    }
    return count;
}

//检查是否有一方全灭
//返回负值表示仍需持续，返回非负则为胜利方的team标记
//实际上只是检测我方人数与当前总人数是否相等或者为0
//更复杂的判断请使用set或者map
//0-我方胜，1-敌方胜，-1-胜负未分
int BattleScene::checkResult()
{
    int team0 = getTeamMateCount(0);
    if (team0 > 0 && team0 == battle_roles_.size())
    {
        return 0;
    }
    if (team0 == 0 && battle_roles_.size() > 0)
    {
        return 1;
    }
    return -1;
}

UiTask<void> BattleScene::calExpGot(UiFlow& ui)
{
    if (no_exp_) {
        co_return;
    }

    head_self_->setVisible(false);

    std::vector<Role*> alive_teammate;

    if (result_ == 0)
    {
        for (auto r : battle_roles_)
        {
            if (r->Team == 0)
            {
                alive_teammate.push_back(r);
            }
        }
    }
    else
    {
        alive_teammate = friends_;
    }

    if (alive_teammate.empty())
    {
        //return;
    }
    //还在场的人获得经验
    for (auto r : alive_teammate)
    {
        r->ExpGot += info_->Exp / alive_teammate.size();
    }

    auto show_exp = std::make_shared<ShowExp>();
    if (result_ == 0)
    {
        show_exp->setText("勝利獲得經驗");
    }
    else
    {
        show_exp->setText("失敗也有經驗");
    }
    show_exp->setRoles(alive_teammate);
    co_await ui.choose(*show_exp);

    //升级，修炼物品
    auto diff = std::make_shared<ShowRoleDifference>();
    for (auto r : alive_teammate)
    {
        if (completed_)
        {
            break;
        }

        Role r0 = *r;    //用于比较的状态

        auto item = Save::getInstance()->getItem(r->PracticeItem);

        if (r->Level >= Role::getMaxValue()->Level)
        {
            //已满级，全加到物品经验
            r->ExpForItem += r->ExpGot;
        }
        else if (item)
        {
            //未满级，平分经验
            r->Exp += r->ExpGot / 2;
            r->ExpForItem += r->ExpGot / 2;
        }
        else
        {
            //其余情况全加到人物经验
            r->Exp += r->ExpGot;
        }
        r->ExpForMakeItem += r->ExpGot;

        //避免越界
        if (r->Exp < r0.Exp)
        {
            r->Exp = Role::getMaxValue()->Exp;
        }
        if (r->ExpForItem < r0.ExpForItem)
        {
            r->ExpForItem = Role::getMaxValue()->Exp;
        }

        //升级
        int change = 0;
        while (r->canLevelUp())
        {
            r->levelUp();
            change++;
        }
        if (change)
        {
            diff->setTwinRole(&r0, r);
            diff->setText("升級");
            co_await ui.choose(*diff);
        }

        //修炼秘笈
        if (item)
        {
            r0 = *r;
            change = 0;
            while (r->canFinishedItem())
            {
                r->useItem(item);
                change++;
            }
            if (change)
            {
                diff->setTwinRole(&r0, r);
                diff->setText(std::format("修煉{}成功", item->Name));
                co_await ui.choose(*diff);
            }
            if (item->MakeItem[0] >= 0 && r->ExpForMakeItem >= item->NeedExpForMakeItem && Event::getInstance()->haveItemBool(item->NeedMaterial))
            {
                std::vector<ItemList> make_item;
                for (int i = 0; i < 5; i++)
                {
                    if (item->MakeItem[i] >= 0)
                    {
                        make_item.push_back({ item->MakeItem[i], item->MakeItemCount[i] });
                    }
                }
                int index = rand_.rand_int(make_item.size());
                auto text = std::make_shared<TextBox>();
                text->setText(std::format("{}修煉{}製藥成功", r->Name, item->Name));
                text->setPosition(300, 160);
                addChild(text);
                co_await Event::getInstance()->addItem(ui, make_item[index].item_id, make_item[index].count);
                Event::getInstance()->addItemWithoutHint(item->NeedMaterial, -1);
                removeChild(text);
                r->ExpForMakeItem = 0;
            }
        }
    }
}

void BattleScene::setupNetwork(std::unique_ptr<BattleNetwork> net, int battle_id)
{
    network_ = std::move(net);
    setID(battle_id);
}

void BattleScene::setupRolePosition(Role* r, int team, int x, int y)
{
    if (r == nullptr)
    {
        return;
    }
    r->setPosition(x, y);
    r->Team = team;
    readFightFrame(r);
    r->FaceTowards = rand_.rand_int(4);
    battle_roles_.push_back(r);
}

UiTask<void> BattleScene::receiveAction(UiFlow& ui, Role* r)
{
    auto waitThis = std::make_shared<DrawableOnCall>([](DrawableOnCall*)
                                                     {
                                                         Font::getInstance()->draw("等待對方玩家行動...", 40, 30, 30, { 200, 200, 50, 255 });
                                                     });
    auto waiting = ui.open(*waitThis);
    auto inputBlock = waiting.blockInput();
    BattleNetwork::SerializableBattleAction action;
    try
    {
        action = co_await network_->getOpponentAction();
    } catch (const asio::system_error& error)
    {
        if (error.code() == asio::error::operation_aborted)
        {
            throw;
        }
        LOG("receive action {}\n", error.what());
        setComplete(true);
        co_return;
    }
    action.print();
    r->Network_Action = action.Action;
    r->Network_ActionX = action.ActionX;
    r->Network_ActionY = action.ActionY;
    r->Network_Item = Save::getInstance()->getItem(action.itemID);
    r->Network_Magic = Save::getInstance()->getMagic(action.magicID);
    r->Network_MoveX = action.MoveX;
    r->Network_MoveY = action.MoveY;
    r->Networked = true;
}

UiTask<void> BattleScene::sendAction(Role* r)
{
    if (r->Network_Action == -1)
    {
        co_return;
    }
    BattleNetwork::SerializableBattleAction action;
    action.Action = r->Network_Action;
    action.ActionX = r->Network_ActionX;
    action.ActionY = r->Network_ActionY;
    if (r->Network_Item)
    {
        action.itemID = r->Network_Item->ID;
    }
    else
    {
        action.itemID = -1;
    }
    if (r->Network_Magic)
    {
        action.magicID = r->Network_Magic->ID;
    }
    else
    {
        action.magicID = 0;
    }
    action.MoveX = r->Network_MoveX;
    action.MoveY = r->Network_MoveY;
    action.print();
    co_await network_->sendMyAction(action);
}

void BattleScene::makeEarthTexture()
{
    if (GameUtil::isLegacyBrowser())
    {
        Engine::getInstance()->destroyTexture("earth");
        return;
    }
    Engine::getInstance()->createRenderedTexture("earth", COORD_COUNT * TILE_W * 2, COORD_COUNT * TILE_H * 2);
    Engine::getInstance()->setRenderTarget("earth");
    Engine::getInstance()->fillColor({ 0, 0, 0, 255 }, 0, 0, COORD_COUNT * TILE_W * 2, COORD_COUNT * TILE_H * 2);

    // TODO: Browser fallback path only
    //二者之差是屏幕中心与大纹理的中心的距离
    for (int i1 = 0; i1 < COORD_COUNT; i1++)
    {
        for (int i2 = 0; i2 < COORD_COUNT; i2++)
        {
            auto p = getPositionOnWholeEarth(i1, i2);
            int num = earth_layer_.data(i1, i2) / 2;
            //无高度地面
            if (num > 0)
            {
                TextureManager::getInstance()->renderTexture("smap", num, p.x, p.y);
            }
        }
    }

    if (TextureManager::getInstance()->getTextureGroup("battle-earth")->getTextureCount() > 0)
    {
        TextureManager::getInstance()->renderTexture("battle-earth", info_->BattleFieldID, 0, 0);
    }

    Engine::getInstance()->resetRenderTarget();
}

UiTask<void> BattleScene::advance(UiFlow ui)
{
    auto& view = *this;
    if (view.battle_roles_.empty())
    {
        view.completeWithResult(0);
        co_return;
    }

    Role* role = nullptr;
    if (view.semi_real_ == 0)
    {
        //选择位于人物数组中的第一个人
        role = view.battle_roles_[0];

        //若第一个人已经行动过，说明所有人都行动了，则清除行动状态，重排人物
        if (role->Acted != 0)
        {
            view.resetRolesAct();
            view.sortRoles();
            role = view.battle_roles_[0];
        }
    }
    else
    {
        //首先试图选出一人
        for (auto r : view.battle_roles_)
        {
            if (r->Progress > 1000)
            {
                role = r;
                break;
            }
        }
        //无法选出人，增加所有人进度条，继续
        if (role == nullptr)
        {
            for (auto r : view.battle_roles_)
            {
                r->Progress += r->Speed / 4;
            }
            co_return;
        }
    }

    view.acting_role_ = role;

    //定位
    view.man_x_ = role->X();
    view.man_y_ = role->Y();
    view.select_x_ = role->X();
    view.select_y_ = role->Y();
    view.head_self_->setRole(role);
    view.head_self_->setState(Widget::NodePass);

    //行动
    co_await view.action(ui, role);

    //如果此人成功行动过，则放到队尾
    if (role->Acted)
    {
        if (view.semi_real_ == 0)
        {
            view.battle_roles_.erase(view.battle_roles_.begin());
            view.battle_roles_.push_back(role);
        }
        else
        {
            role->Progress -= 1000;
            view.resetRolesAct();
        }
        view.poisonEffect(role);
    }

    //清除被击退的人物
    co_await view.clearDead(ui);

    //检测战斗结果
    int battle_result = view.checkResult();

    //我方胜
    if (battle_result >= 0)
    {
        view.result_ = battle_result;
        if (view.result_ == 0 || view.result_ == 1 && view.fail_exp_)
        {
            co_await view.calExpGot(ui);
        }
        view.setComplete(true);
    }
}

UiTask<int> BattleScene::run(UiFlow& ui)
{
    auto& view = *this;
    onOpen(
        [this](UiFlow flow)
        {
            return initialize(std::move(flow));
        });
    onUpdate(
        [this](UiFlow flow)
        {
            return advance(std::move(flow));
        });
    UiScopeExit cleanup([&]
                        {
                            //清空全部角色的位置层
                            for (auto r : Save::getInstance()->getRoles())
                            {
                                r->setRolePositionLayer(nullptr);
                            }
                        });

    co_return co_await ui.run(view);
}

UiTask<void> BattleScene::initialize(UiFlow ui)
{
    auto& view = *this;
    view.calViewRegion();

    Audio::getInstance()->playMusic(view.info_->Music);
    //注意此时才能得到窗口的大小，用来设置头像的位置
    view.head_self_->setPosition(80, 100);

    //makeEarthTexture();    //先生成地面，可以减少一些画图次数，不使用

    co_await view.readBattleInfo(ui);
    //初始状态
    for (auto r : view.battle_roles_)
    {
        view.setRoleInitState(r);
        r->Progress = 0;
    }
    //排序
    view.sortRoles();
    view.acting_role_ = view.battle_roles_[0];
}
