#include "MainScene.h"
#include "Console.h"
#include "DayNightSystem.h"
#include "Fade.h"
#include "Font.h"
#include "GameUtil.h"
#include "GrpIdxFile.h"
#include "MainScenePaper.h"
#include "Random.h"
#include "Save.h"
#include "SubScene.h"
#include "TextureManager.h"
#include "UI.h"
#include "UISave.h"
#include "Weather.h"
#include <algorithm>
#include <cmath>

MainScene::MainScene()
{
    full_window_ = 1;
    COORD_COUNT = MAINMAP_COORD_COUNT;

    if (!data_readed_)
    {
        MapSquareInt earth_layer1(COORD_COUNT), surface_layer1(COORD_COUNT), building_layer1(COORD_COUNT);

        earth_layer_.resize(COORD_COUNT);
        surface_layer_.resize(COORD_COUNT);
        building_layer_.resize(COORD_COUNT);
        build_x_layer_.resize(COORD_COUNT);
        build_y_layer_.resize(COORD_COUNT);

        int length = COORD_COUNT * COORD_COUNT * sizeof(MAP_INT);

        GrpIdxFile::readFile(GameUtil::PATH() + "resource/earth.002", &earth_layer1.data(0), length);
        GrpIdxFile::readFile(GameUtil::PATH() + "resource/surface.002", &surface_layer1.data(0), length);
        GrpIdxFile::readFile(GameUtil::PATH() + "resource/building.002", &building_layer1.data(0), length);
        GrpIdxFile::readFile(GameUtil::PATH() + "resource/buildx.002", &build_x_layer_.data(0), length);
        GrpIdxFile::readFile(GameUtil::PATH() + "resource/buildy.002", &build_y_layer_.data(0), length);

        divide2(earth_layer1, earth_layer_);
        divide2(surface_layer1, surface_layer_);
        divide2(building_layer1, building_layer_);
    }
    data_readed_ = true;

    cloud_group_ = std::make_shared<CloudGroup>();
    cloud_group_->init(100, COORD_COUNT * TILE_W * 2, COORD_COUNT * TILE_H * 2);
    addChild(cloud_group_);
    //getEntrance();
    addChild(Weather::getInstance());
}

MainScene::~MainScene()
{
}

std::shared_ptr<MainScene> MainScene::getInstance()
{
    static std::shared_ptr<MainScene> ms = []() -> std::shared_ptr<MainScene>
    {
        //{
        //    LOG("Main scene mode: Paper\n");
        //    return std::make_shared<MainScenePaper>();
        //}
        //LOG("Main scene mode: Normal\n");
        return std::make_shared<MainScene>();
    }();
    return ms;
}

void MainScene::divide2(MapSquareInt& m1, MapSquare<Object>& m)
{
    for (int i = 0; i < m1.squareSize(); i++)
    {
        m1.data(i) /= 2;
        if (m1.data(i) > 0)
        {
            m.data(i).tex_ = TextureManager::getInstance()->getTexture("mmap", m1.data(i));
            auto pic = m1.data(i);
            auto& a = m.data(i);
            if (pic == 419 || pic >= 306 && pic <= 335)
            {
                a.material_ = ObjectMaterial::Water;
                a.can_walk_ = 0;
            }
            else if (pic >= 179 && pic <= 181 || pic >= 253 && pic <= 335 || pic >= 508 && pic <= 511)
            {
                a.material_ = ObjectMaterial::Water;
                a.can_walk_ = 1;
            }
            else if (pic >= 1008 && pic <= 1164 || pic >= 1214 && pic <= 1238)
            {
                a.material_ = ObjectMaterial::Wood;
            }
        }
        else
        {
            m.data(i).tex_ = nullptr;
        }
    }
}

void MainScene::draw()
{
    Color ambient_color{ 255, 255, 255, 255 };
    Engine::getInstance()->setRenderTarget("scene");

    struct DrawInfo
    {
        int index;
        TextureWarpper* tex;
        Point p;
    };

    //Timer t1;
    //std::map<int, DrawInfo> map;
    static std::vector<DrawInfo> building_vec(10000);
    int building_count = 0;
    //TextureManager::getInstance()->renderTexture("mmap", 0, 0, 0);
    Engine::getInstance()->fillColor({ 0, 0, 0, 255 }, 0, 0, -1, -1);

    //新的画地面方法
    if (TextureManager::getInstance()->getTextureGroup("mmap-earth")->getTextureCount() > 0)
    {
        const int earth_size = TILE_W * 480 * 2;
        auto pe = getWalkingPositionOnRender(0, 0);
        int earth_x = pe.x - earth_size / 2;
        int earth_y = pe.y - TILE_H * 2 + 1;
        int view_w, view_h;
        Engine::getInstance()->getAssistTextureSize("scene", view_w, view_h);
        Engine::getInstance()->createAssistTexture("temp", view_w, view_h);
        Engine::getInstance()->setRenderTarget("temp");
        for (int i = 0; i < 8; i++)
        {
            for (int j = 0; j < 8; j++)
            {
                int x = i * earth_size / 8 + earth_x;
                int y = j * earth_size / 8 / 2 + earth_y;
                int w = earth_size / 8;
                int h = earth_size / 8 / 2;
                if (x > view_w || y > view_h || x + w < 0 || y + h < 0)
                {
                    continue;
                }
                TextureManager::getInstance()->renderTexture("mmap-earth", i + j * 8, i * earth_size / 8 + earth_x, j * earth_size / 8 / 2 + earth_y);
            }
        }
        Engine::getInstance()->setRenderTarget("scene");
        std::vector<float> brightness_v(4, 0);
        brightness_v[0] = 0.5f;
        brightness_v[2] = 0;
        std::vector<Color> color_v(4, ambient_color);
        auto temp_texture = Engine::getInstance()->getTexture("temp");
        Rect r = { 0, 0, view_w, view_h };
        Engine::getInstance()->renderTextureLight(temp_texture, nullptr, &r, color_v, brightness_v);
    }

    //下面的15是下方较高贴图的余量，其余场景同
    for (int sum = -view_sum_region_; sum <= view_sum_region_ + 15; sum++)
    {
        for (int i = -view_width_region_; i <= view_width_region_; i++)
        {
            int ix = man_x_ + i + (sum / 2);
            int iy = man_y_ - i + (sum - sum / 2);
            auto p = getWalkingPositionOnRender(ix, iy);
            p.x += x_;
            p.y += y_;
            //auto p = getMapPoint(ix, iy, *_Mx, *_My);
            if (!isOutLine(ix, iy))
            {
                //共分3层，地面，表面，建筑，主角包括在建筑中
                if (TextureManager::getInstance()->getTextureGroup("mmap-earth")->getTextureCount() == 0)
                {
                    //调试模式下不画出地面，图的数量太多占用CPU很大--取消
                    if (earth_layer_.data(ix, iy).getTexture())
                    {
                        TextureManager::getInstance()->renderTexture(earth_layer_.data(ix, iy).getTexture(), p.x, p.y, { ambient_color });
                    }
                    if (surface_layer_.data(ix, iy).getTexture())
                    {
                        TextureManager::getInstance()->renderTexture(surface_layer_.data(ix, iy).getTexture(), p.x, p.y, { ambient_color });
                    }
                }
                if (building_layer_.data(ix, iy).getTexture())
                {
                    //根据图片的宽度计算图的中点, 为避免出现小数, 实际是中点坐标的2倍
                    //次要排序依据是y坐标
                    //直接设置z轴
                    auto tex = building_layer_.data(ix, iy).getTexture();
                    auto w = tex->w;
                    auto h = tex->h;
                    auto dy = tex->dy;
                    int c = ((ix + iy) - (w + TILE_W * 2 - 1) / (TILE_W * 2) - (dy - h + 1) / (TILE_H / 2)) * 1024 + ix;
                    //map[2 * c + 1] = { 2*c+1, t, p };
                    building_vec[building_count++] = { 2 * c + 1, tex, p };
                }
                if (ix == man_x_ && iy == man_y_)
                {
                    if (isWater(man_x_, man_y_))
                    {
                        man_pic_ = SHIP_PIC_0 + Scene::towards_ * SHIP_PIC_COUNT + step_;
                    }
                    else
                    {
                        man_pic_ = MAN_PIC_0 + Scene::towards_ * MAN_PIC_COUNT + step_;    //每个方向的第一张是静止图
                        if (rest_time_ >= BEGIN_REST_TIME)
                        {
                            man_pic_ = REST_PIC_0 + Scene::towards_ * REST_PIC_COUNT + (rest_time_ - BEGIN_REST_TIME) / REST_INTERVAL % REST_PIC_COUNT;
                        }
                    }
                    double visual_x = ix + (walking_ ? (walk_to_.x - ix) * walk_progress_ : 0);
                    double visual_y = iy + (walking_ ? (walk_to_.y - iy) * walk_progress_ : 0);
                    int c = int(std::lround(2 * (1024 * (visual_x + visual_y) + visual_x)));
                    auto man_p = getPositionOnRender(ix, iy, man_x_, man_y_);
                    man_p.x += x_;
                    man_p.y += y_;
                    building_vec[building_count++] = { c, TextureManager::getInstance()->getTexture("mmap", man_pic_), man_p };
                }
            }
        }
    }
    //for (auto i = map.begin(); i != map.end(); i++)
    //{
    //    TextureManager::getInstance()->renderTexture("mmap", i->second.i, i->second.p.x, i->second.p.y);
    //}

    auto sort_building = [](DrawInfo& d1, DrawInfo& d2)
    {
        return d1.index < d2.index;
    };
    std::sort(building_vec.begin(), building_vec.begin() + building_count, sort_building);
    for (int i = 0; i < building_count; i++)
    {
        auto& d = building_vec[i];
        std::vector<float> brightness_v(4, 0);
        brightness_v[0] = 1.0f;
        brightness_v[2] = 0;
        TextureManager::getInstance()->renderTexture(d.tex, d.p.x, d.p.y,
            { ambient_color, 255, 1, 1, 0, 0, std::vector<Color>(4, ambient_color), brightness_v });
    }
    auto p = getWalkingPositionOnRender(cursor_x_, cursor_y_);
    TextureManager::getInstance()->renderTexture("mmap", 1, p.x, p.y, { { 255, 255, 255, 255 }, 128 });

    //LOG("%d buildings in %g s.\n", building_count, t1.getElapsedTime());
    //Engine::getInstance()->setColor(Engine::getInstance()->getTexture(), { 227, 207, 87, 255 });
    renderLanternScene({ render_center_x_ + x_, render_center_y_ + y_ - TILE_H * 3 });
}

void MainScene::backRun()
{
    rest_time_++;    //只要出现走动，rest_time就会清零
    //云的贴图
    auto offset = walking_ ? getWalkOffset() : Point{ 0, 0 };
    view_cloud_ = cloud_group_->setPositionOnScreen(man_x_, man_y_, render_center_x_ + offset.x, render_center_y_ + offset.y);

    Weather::getInstance()->setWeather(inNorth(), view_cloud_);
}

bool MainScene::updateWalkingAndCheckEntrance()
{
    if (!updateWalking() || !checkEntrance(man_x_, man_y_)) { return false; }
    total_step_ = 0;
    return true;
}

void MainScene::updateFrame()
{
    auto engine = Engine::getInstance();
    if (updateWalkingAndCheckEntrance()) { return; }
    if (!walking_ && way_que_.empty() && mouse_event_x_ >= 0 && mouse_event_y_ >= 0)
    {
        auto target = Point{ mouse_event_x_, mouse_event_y_ };
        setMouseEventPoint(-1, -1);
        if (calDistance(man_x_, man_y_, target.x, target.y) == 1)
        {
            towards_ = calTowards(man_x_, man_y_, target.x, target.y);
            checkEntrance(target.x, target.y);
        }
        walk_next_started_ = -1;
    }
    //强制进入，通常用于开始
    if (force_submap_ >= 0)
    {
        cancelWalking();
        way_que_.clear();
        setMouseEventPoint(-1, -1);
        setVisible(true);
        auto sub_map = std::make_shared<SubScene>(force_submap_);
        sub_map->setManViewPosition(force_submap_x_, force_submap_y_);
        sub_map->setTowards(towards_);
        sub_map->setForceBeginEvent(force_event_);
        sub_map->run();
        towards_ = sub_map->towards_;
        //Fade::fadeIn(8);
        force_submap_ = -1;
        force_event_ = -1;
    }

    if (engine->gameControllerGetButton(GAMEPAD_BUTTON_START)) { openGameMenu(); }

    //LOG("{} {} {}\n",current_frame_, Engine::getTicks(), Timer::getNowAsString());
    int x = man_x_, y = man_y_;
    if (!walking_ && (walkingDuration() || engine->getTicks() - pre_pressed_ticks_ > key_walk_delay_))
    {
        //键盘走路部分，检测4个方向键
        int pressed = 0;
        pre_pressed_ticks_ = engine->getTicks();
        auto axis_x = engine->gameControllerGetAxis(GAMEPAD_AXIS_LEFTX);
        auto axis_y = engine->gameControllerGetAxis(GAMEPAD_AXIS_LEFTY);
        if (abs(axis_x) < 10000) { axis_x = 0; }
        if (abs(axis_y) < 10000) { axis_y = 0; }
        if (axis_x != 0 || axis_y != 0)
        {
            Pointf axis{ float(axis_x), float(axis_y) };
            auto to = realTowardsToFaceTowards(axis);
            if (to == Towards_LeftUp) { pressed = K_LEFT; }
            if (to == Towards_LeftDown) { pressed = K_DOWN; }
            if (to == Towards_RightDown) { pressed = K_RIGHT; }
            if (to == Towards_RightUp) { pressed = K_UP; }
        }
        if (engine->gameControllerGetButton(GAMEPAD_BUTTON_DPAD_LEFT)) { pressed = K_LEFT; }
        if (engine->gameControllerGetButton(GAMEPAD_BUTTON_DPAD_DOWN)) { pressed = K_DOWN; }
        if (engine->gameControllerGetButton(GAMEPAD_BUTTON_DPAD_RIGHT)) { pressed = K_RIGHT; }
        if (engine->gameControllerGetButton(GAMEPAD_BUTTON_DPAD_UP)) { pressed = K_UP; }
        if (engine->checkKeyPress(K_A)) { pressed = K_LEFT; }
        if (engine->checkKeyPress(K_S)) { pressed = K_DOWN; }
        if (engine->checkKeyPress(K_D)) { pressed = K_RIGHT; }
        if (engine->checkKeyPress(K_W)) { pressed = K_UP; }

        for (auto i = int(K_RIGHT); i <= int(K_UP); i++)
        {
            if (i != pre_pressed_ && engine->checkKeyPress(i))
            {
                pressed = i;
            }
        }
        if (pressed == 0 && engine->checkKeyPress(pre_pressed_))
        {
            pressed = pre_pressed_;
        }
        pre_pressed_ = pressed;

        if (pressed)
        {
            way_que_.clear();
            setMouseEventPoint(-1, -1);
            //注意，中间空出几个步数是为了可以单步行动，子场景同
            if (walkingDuration() || total_step_ < 1 || total_step_ >= first_step_delay_)
            {
                changeTowardsByKey(pressed);
                getTowardsPosition(man_x_, man_y_, towards_, &x, &y);
                tryWalk(x, y);
            }
            total_step_++;
        }
        else
        {
            if (rest_time_ > 2) { total_step_ = 0; }    //虚拟按键中间可能出现空白帧，此处减少清空的情况，为了第一步可以不连续
        }

        if (pressed && !walking_ && checkEntrance(x, y))
        {
            way_que_.clear();
            total_step_ = 0;
        }

        if (!way_que_.empty())
        {
            Point p = way_que_.back();
            x = p.x;
            y = p.y;
            auto tw = calTowards(man_x_, man_y_, x, y);
            if (tw != Towards_None)
            {
                towards_ = tw;
            }
            tryWalk(x, y);
            way_que_.pop_back();
            if (!walking_ && way_que_.empty() && mouse_event_x_ >= 0 && mouse_event_y_ >= 0)
            {
                towards_ = calTowards(man_x_, man_y_, mouse_event_x_, mouse_event_y_);
                if (checkEntrance(mouse_event_x_, mouse_event_y_))
                {
                    way_que_.clear();
                    setMouseEventPoint(-1, -1);
                }
            }
        }
    }
    if (!walking_) { walk_next_started_ = -1; }
}

void MainScene::dealEvent(EngineEvent& e)
{
    // Tab激活控制台
    if (e.type == EVENT_KEY_UP && e.key.key == K_TAB
        || (e.type == EVENT_GAMEPAD_BUTTON_UP && e.gbutton.button == GAMEPAD_BUTTON_BACK))
    {
        if (!interruptWalking()) { return; }
        Console c;
    }
    if ((e.type == EVENT_KEY_UP && e.key.key == K_ESCAPE)
        || (e.type == EVENT_MOUSE_BUTTON_UP && e.button.button == BUTTON_RIGHT))
    {
        openGameMenu();
    }

    int cursor_mx, cursor_my;
    Engine::getInstance()->getMouseStateInStartWindow(cursor_mx, cursor_my);
    auto cursor = getWalkingMousePosition(cursor_mx, cursor_my);
    cursor_x_ = cursor.x;
    cursor_y_ = cursor.y;

    //鼠标寻路
    if (e.type == EVENT_MOUSE_BUTTON_UP && e.button.button == BUTTON_LEFT)
    {
        setMouseEventPoint(-1, -1);
        int mx, my;
        Engine::getInstance()->getMouseStateInStartWindow(mx, my);
        Point p = getWalkingMousePosition(mx, my);
        int x = walking_ ? walk_to_.x : man_x_;
        int y = walking_ ? walk_to_.y : man_y_;
        way_que_.clear();
        if (canWalk(p.x, p.y) /* && !isOutScreen(p.x, p.y)*/)
        {
            FindWay(x, y, p.x, p.y);
        }
        //如果是建筑，在此建筑的附近试图查找入口
        if (isBuilding(p.x, p.y))
        {
            int buiding_x = build_x_layer_.data(p.x, p.y);
            int buiding_y = build_y_layer_.data(p.x, p.y);
            bool found_entrance = false;
            for (int ix = buiding_x + 1; ix > buiding_x - 9; ix--)
            {
                for (int iy = buiding_y + 1; iy > buiding_y - 9; iy--)
                {
                    if (build_x_layer_.data(ix, iy) == buiding_x && build_y_layer_.data(ix, iy) == buiding_y && checkEntrance(ix, iy, true))
                    {
                        p.x = ix;
                        p.y = iy;    //p的值变化了
                        found_entrance = true;
                        break;
                    }
                }
                if (found_entrance)
                {
                    break;
                }
            }
            if (found_entrance)
            {
                //在入口四周查找一个可以走到的地方
                std::vector<Point> ps;
                if (canWalk(p.x - 1, p.y))
                {
                    ps.push_back({ p.x - 1, p.y });
                }
                if (canWalk(p.x + 1, p.y))
                {
                    ps.push_back({ p.x + 1, p.y });
                }
                if (canWalk(p.x, p.y - 1))
                {
                    ps.push_back({ p.x, p.y - 1 });
                }
                if (canWalk(p.x, p.y + 1))
                {
                    ps.push_back({ p.x, p.y + 1 });
                }
                if (!ps.empty())
                {
                    RandomDouble r;
                    int i = r.rand_int(ps.size());
                    FindWay(x, y, ps[i].x, ps[i].y);
                    setMouseEventPoint(p.x, p.y);
                }
            }
        }
    }
}

bool MainScene::interruptWalking()
{
    if (updateWalkingAndCheckEntrance()) { return false; }
    cancelWalking();
    way_que_.clear();
    setMouseEventPoint(-1, -1);
    return true;
}

void MainScene::openGameMenu()
{
    if (!interruptWalking()) { return; }
    UI::getInstance()->run();
}

void MainScene::onEntrance()
{
    calViewRegion();
    //if (force_submap_ >= 0)
    //{
    //    forceEnterSubScene(force_submap_, force_submap_x_, force_submap_y_);
    //}
    //一大块地面的纹理
    //earth_texture = Engine::getInstance()->createRenderedTexture(COORD_COUNT * TILE_W * 2, COORD_COUNT * TILE_H * 2);
}

void MainScene::onExit()
{
}

void MainScene::onPressedCancel()
{
}

void MainScene::tryWalk(int x, int y)
{
    if (walking_) { return; }
    if (canWalk(x, y))
    {
        if (!beginWalking(x, y, man_x_, man_y_))
        {
            setManPosition(x, y);
        }
    }
    step_++;
    if (isWater(man_x_, man_y_))
    {
        step_ = step_ % SHIP_PIC_COUNT;
    }
    else
    {
        if (step_ >= MAN_PIC_COUNT)
        {
            step_ = 1;
        }
    }
    rest_time_ = 0;
}

void MainScene::setEntrance()
{
}

bool MainScene::isBuilding(int x, int y)
{
    if (isOutLine(x, y))
    {
        return false;
    }
    return (building_layer_.data(build_x_layer_.data(x, y), build_y_layer_.data(x, y)).getTexture() != nullptr);
}

int MainScene::isWater(int x, int y)
{
    return earth_layer_.data(x, y).material_ == ObjectMaterial::Water;
}

bool MainScene::isOutScreen(int x, int y)
{
    return (abs(man_x_ - x) >= 2 * view_width_region_ || abs(man_y_ - y) >= view_sum_region_);
}

bool MainScene::canWalk(int x, int y)
{
    //这里不需要加，实际上入口都是无法走到的
    if (isOutLine(x, y) || isBuilding(x, y))    // || isWater(x, y))
    {
        return false;
    }
    else
    {
        return true;
    }
}

bool MainScene::checkEntrance(int x, int y, bool only_check /*= false*/)
{
    for (int i = 0; i < Save::getInstance()->getSubMapInfos().size(); i++)
    {
        auto s = Save::getInstance()->getSubMapInfo(i);
        if (x == s->MainEntranceX1 && y == s->MainEntranceY1 || x == s->MainEntranceX2 && y == s->MainEntranceY2)
        {
            bool can_enter = false;
            if (s->EntranceCondition == 0)
            {
                can_enter = true;
            }
            else if (s->EntranceCondition == 2)
            {
                //注意进入条件2的设定
                for (auto r : Save::getInstance()->Team)
                {
                    if (Save::getInstance()->getRole(r)->Speed >= 70)
                    {
                        can_enter = true;
                        break;
                    }
                }
            }
            if (only_check)
            {
                return true;
            }
            if (can_enter)
            {
                cancelWalking();
                way_que_.clear();
                setMouseEventPoint(-1, -1);
                UISave::autoSave();
                //这里看起来要主动多画一帧，待修
                drawAndPresent();
                auto sub_map = std::make_shared<SubScene>(i);
                sub_map->setManViewPosition(s->EntranceX, s->EntranceY);
                sub_map->run();
                towards_ = sub_map->towards_;
                //Fade::fadeIn(8);
                return true;
            }
        }
    }
    return false;
}

void MainScene::forceEnterSubScene(int submap_id, int x, int y, int event)
{
    force_submap_ = submap_id;
    if (x >= 0)
    {
        force_submap_x_ = x;
    }
    if (y >= 0)
    {
        force_submap_y_ = y;
    }
    force_event_ = event;
    setVisible(false);
}
