#include "UiFlow.h"
#include "BattleInbox.h"
#include "MainScene.h"
#include "ChessApplicationSessionHost.h"
#include "ChessGuiSessionAdapter.h"
#include "Console.h"
#include "GameUtil.h"
#include "GrpIdxFile.h"
#include "Random.h"
#include "Save.h"
#include "SubScene.h"
#include "TextureManager.h"
#include "UI.h"
#include "UISave.h"
#include "Weather.h"

MainScene::MainScene()
{
    full_window_ = 1;
    COORD_COUNT = MAINMAP_COORD_COUNT;

    cloud_group_ = std::make_shared<CloudGroup>();
    cloud_group_->init(100, COORD_COUNT * TILE_W * 2, COORD_COUNT * TILE_H * 2);
    addChild(cloud_group_);
    //getEntrance();
}

void MainScene::ensureDataLoaded()
{
    if (data_readed_)
    {
        return;
    }
    data_readed_ = true;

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

MainScene::~MainScene()
{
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

void MainScene::drawBackground()
{
    ensureDataLoaded();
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
        const int earth_size = 17280;
        auto pe = getPositionOnRender(0, 0, man_x_, man_y_);
        int earth_x = pe.x - earth_size / 2;
        int earth_y = pe.y - 17;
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
        brightness_v[2] = 0.0f;
        std::vector<Color> color_v(4, { 255, 255, 255, 255 });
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
            auto p = getPositionOnRender(ix, iy, man_x_, man_y_);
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
                        TextureManager::getInstance()->renderTexture(earth_layer_.data(ix, iy).getTexture(), p.x, p.y);
                    }
                    if (surface_layer_.data(ix, iy).getTexture())
                    {
                        TextureManager::getInstance()->renderTexture(surface_layer_.data(ix, iy).getTexture(), p.x, p.y);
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
                    int c = ((ix + iy) - (w + 35) / 36 - (dy - h + 1) / 9) * 1024 + ix;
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
                    int c = 1024 * (ix + iy) + ix;
                    //map[2 * c] = {2*c, man_pic_, p };
                    building_vec[building_count++] = { 2 * c, TextureManager::getInstance()->getTexture("mmap", man_pic_), p };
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
        brightness_v[2] = 0.0f;
        TextureManager::getInstance()->renderTexture(d.tex, d.p.x, d.p.y,
            TextureManager::RenderInfo{ { 255, 255, 255, 255 }, 255, 1, 1, 0, 0, {}, brightness_v });
    }

    auto p = getPositionOnRender(cursor_x_, cursor_y_, man_x_, man_y_);
    TextureManager::getInstance()->renderTexture("mmap", 1, p.x, p.y, TextureManager::RenderInfo{ { 255, 255, 255, 255 }, 128 });
    //LOG("%d buildings in %g s.\n", building_count, t1.getElapsedTime());
    //Engine::getInstance()->setColor(Engine::getInstance()->getTexture(), { 227, 207, 87, 255 });
    Engine::getInstance()->renderTextureToMain("scene");
}

void MainScene::backRun()
{
    rest_time_++;    //只要出现走动，rest_time就会清零
    //云的贴图
    view_cloud_ = cloud_group_->setPositionOnScreen(man_x_, man_y_, render_center_x_, render_center_y_);
    Weather::getInstance()->setWeather(inNorth(), view_cloud_);
}

Widget::PointerResult MainScene::onPointerEvent(const PointerEvent& event)
{
    if (event.button != SDL_BUTTON_LEFT)
    {
        return Scene::onPointerEvent(event);
    }
    if (event.phase == PointerPhase::ButtonDown)
    {
        return event.insidePresent ? PointerResult::Captured : PointerResult::Ignored;
    }
    if (event.phase != PointerPhase::ButtonUp)
    {
        return PointerResult::Handled;
    }

    const auto point = event.uiPosition;

    const int x = man_x_;
    const int y = man_y_;
    setMouseEventPoint(-1, -1);
    Point p = getMousePosition(point.x, point.y, x, y);
    way_que_.clear();
    if (canWalk(p.x, p.y))
    {
        FindWay(x, y, p.x, p.y);
    }
    if (isBuilding(p.x, p.y))
    {
        const int buildingX = build_x_layer_.data(p.x, p.y);
        const int buildingY = build_y_layer_.data(p.x, p.y);
        bool foundEntrance = false;
        for (int ix = buildingX + 1; ix > buildingX - 9 && !foundEntrance; --ix)
        {
            for (int iy = buildingY + 1; iy > buildingY - 9; --iy)
            {
                if (build_x_layer_.data(ix, iy) == buildingX
                    && build_y_layer_.data(ix, iy) == buildingY
                    && isEntrance(ix, iy))
                {
                    p = { ix, iy };
                    foundEntrance = true;
                    break;
                }
            }
        }
        if (foundEntrance)
        {
            std::vector<Point> candidates;
            if (canWalk(p.x - 1, p.y))
            {
                candidates.push_back({ p.x - 1, p.y });
            }
            if (canWalk(p.x + 1, p.y))
            {
                candidates.push_back({ p.x + 1, p.y });
            }
            if (canWalk(p.x, p.y - 1))
            {
                candidates.push_back({ p.x, p.y - 1 });
            }
            if (canWalk(p.x, p.y + 1))
            {
                candidates.push_back({ p.x, p.y + 1 });
            }
            if (!candidates.empty())
            {
                RandomDouble random;
                const auto& destination = candidates[random.rand_int(candidates.size())];
                FindWay(x, y, destination.x, destination.y);
                setMouseEventPoint(p.x, p.y);
            }
        }
    }

    return PointerResult::Handled;
}

bool MainScene::onCancel()
{
    commands_.publish({ UiCommand::Kind::Cancel });
    return true;
}

bool MainScene::onContextMenu()
{
    commands_.publish({ UiCommand::Kind::ContextMenu });
    return true;
}

void MainScene::tryWalk(int x, int y)
{
    if (canWalk(x, y))
    {
        man_x_ = x;
        man_y_ = y;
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
    ensureDataLoaded();
    if (isOutLine(x, y))
    {
        return false;
    }
    return (building_layer_.data(build_x_layer_.data(x, y), build_y_layer_.data(x, y)).getTexture() != nullptr);
}

int MainScene::isWater(int x, int y)
{
    ensureDataLoaded();
    return earth_layer_.data(x, y).material_ == ObjectMaterial::Water;
}

bool MainScene::isOutScreen(int x, int y)
{
    return (abs(man_x_ - x) >= 2 * view_width_region_ || abs(man_y_ - y) >= view_sum_region_);
}

bool MainScene::canWalk(int x, int y)
{
    ensureDataLoaded();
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

UiTask<bool> MainScene::checkEntrance(UiFlow& ui, int x, int y)
{
    ensureDataLoaded();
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
            if (can_enter)
            {
                UISave::autoSave(ui);
                //这里看起来要主动多画一帧，待修
                co_await ui.nextFrame();
                auto sub_map = std::make_shared<SubScene>(i);
                sub_map->setManViewPosition(s->EntranceX, s->EntranceY);
                co_await sub_map->run(ui);
                towards_ = sub_map->towards_;
                co_return true;
            }
        }
    }
    co_return false;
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

UiTask<void> MainScene::handleAction(UiFlow& ui, UiCommand action)
{
    auto& view = *this;
    if (action.kind == UiCommand::Kind::Console)
    {
        Console console;
        co_await console.run(ui);
        co_return;
    }
    switch (action.kind)
    {
    case UiCommand::Kind::Cancel:
    {
        co_await KysChess::ChessGuiSessionAdapter(
            KysChess::applicationChessSession())
            .showContextMenu(ui);
        co_return;
    }
    case UiCommand::Kind::ContextMenu:
    {
        co_await KysChess::ChessGuiSessionAdapter(
            KysChess::applicationChessSession())
            .showSystemMenu(ui);
        co_return;
    }
    default:
        break;
    }
}

UiTask<void> MainScene::advance(UiFlow& ui, EngineEvent& event)
{
    auto& view = *this;
    auto engine = Engine::getInstance();
    //强制进入，通常用于开始
    if (view.force_submap_ >= 0)
    {
        view.setVisible(true);
        auto sub_map = std::make_shared<SubScene>(view.force_submap_);
        sub_map->setManViewPosition(view.force_submap_x_, view.force_submap_y_);
        sub_map->setTowards(view.towards_);
        sub_map->setForceBeginEvent(view.force_event_);
        co_await sub_map->run(ui);
        view.towards_ = sub_map->towards_;
        view.force_submap_ = -1;
        view.force_event_ = -1;
    }

    //LOG("{} {} {}\n",current_frame_, Engine::getTicks(), Timer::getNowAsString());
    int x = view.man_x_, y = view.man_y_;
    if (engine->getTicks() - view.pre_pressed_ticks_ > view.key_walk_delay_)
    {
        //键盘走路部分，检测4个方向键
        int pressed = 0;
        view.pre_pressed_ticks_ = engine->getTicks();
        auto axis_x = engine->gameControllerGetAxis(GAMEPAD_AXIS_LEFTX);
        auto axis_y = engine->gameControllerGetAxis(GAMEPAD_AXIS_LEFTY);
        if (abs(axis_x) < 10000)
        {
            axis_x = 0;
        }
        if (abs(axis_y) < 10000)
        {
            axis_y = 0;
        }
        if (axis_x != 0 || axis_y != 0)
        {
            Pointf axis{ float(axis_x), float(axis_y) };
            auto to = realTowardsToFaceTowards(axis);
            if (to == Towards_LeftUp)
            {
                pressed = K_LEFT;
            }
            if (to == Towards_LeftDown)
            {
                pressed = K_DOWN;
            }
            if (to == Towards_RightDown)
            {
                pressed = K_RIGHT;
            }
            if (to == Towards_RightUp)
            {
                pressed = K_UP;
            }
        }
        if (engine->gameControllerGetButton(GAMEPAD_BUTTON_DPAD_LEFT))
        {
            pressed = K_LEFT;
        }
        if (engine->gameControllerGetButton(GAMEPAD_BUTTON_DPAD_DOWN))
        {
            pressed = K_DOWN;
        }
        if (engine->gameControllerGetButton(GAMEPAD_BUTTON_DPAD_RIGHT))
        {
            pressed = K_RIGHT;
        }
        if (engine->gameControllerGetButton(GAMEPAD_BUTTON_DPAD_UP))
        {
            pressed = K_UP;
        }
        if (engine->checkKeyPress(K_A))
        {
            pressed = K_LEFT;
        }
        if (engine->checkKeyPress(K_S))
        {
            pressed = K_DOWN;
        }
        if (engine->checkKeyPress(K_D))
        {
            pressed = K_RIGHT;
        }
        if (engine->checkKeyPress(K_W))
        {
            pressed = K_UP;
        }

        for (auto i = int(K_RIGHT); i <= int(K_UP); i++)
        {
            if (i != view.pre_pressed_ && engine->checkKeyPress(i))
            {
                pressed = i;
            }
        }
        if (pressed == 0 && engine->checkKeyPress(view.pre_pressed_))
        {
            pressed = view.pre_pressed_;
        }
        view.pre_pressed_ = pressed;

        if (pressed)
        {
            //注意，中间空出几个步数是为了可以单步行动，子场景同
            if (view.total_step_ < 1 || view.total_step_ >= view.first_step_delay_)
            {
                view.changeTowardsByKey(pressed);
                view.getTowardsPosition(view.man_x_, view.man_y_, view.towards_, &x, &y);
                view.tryWalk(x, y);
            }
            view.total_step_++;
        }
        else
        {
            if (view.rest_time_ > 2)
            {
                view.total_step_ = 0;
            }    //虚拟按键中间可能出现空白帧，此处减少清空的情况，为了第一步可以不连续
        }

        if (pressed && co_await view.checkEntrance(ui, x, y))
        {
            view.way_que_.clear();
            view.total_step_ = 0;
        }

        if (!view.way_que_.empty())
        {
            Point p = view.way_que_.back();
            x = p.x;
            y = p.y;
            auto tw = view.calTowards(view.man_x_, view.man_y_, x, y);
            if (tw != Towards_None)
            {
                view.towards_ = tw;
            }
            view.tryWalk(x, y);
            view.way_que_.pop_back();
            if (view.way_que_.empty() && view.mouse_event_x_ >= 0 && view.mouse_event_y_ >= 0)
            {
                view.towards_ = view.calTowards(view.man_x_, view.man_y_, view.mouse_event_x_, view.mouse_event_y_);
                if (co_await view.checkEntrance(ui, view.mouse_event_x_, view.mouse_event_y_))
                {
                    view.way_que_.clear();
                    view.setMouseEventPoint(-1, -1);
                }
            }
        }
    }
    view.calCursorPosition(view.man_x_, view.man_y_);
}

UiTask<int> MainScene::run(UiFlow& ui)
{
    auto& view = *this;
    auto presentation = ui.open(view);
    auto weather = ui.openWithoutInput(*Weather::getInstance());

    view.calViewRegion();
    //if (force_submap_ >= 0)
    //{
    //    forceEnterSubScene(force_submap_, force_submap_x_, force_submap_y_);
    //}
    //一大块地面的纹理
    //earth_texture = Engine::getInstance()->createRenderedTexture(COORD_COUNT * TILE_W * 2, COORD_COUNT * TILE_H * 2);
    BattleInbox<UiCommand> inbox([]
                                 {
                                     return true;
                                 });
    while (!view.isComplete())
    {
        const auto event = co_await inbox.waitFor(presentation, view.commands());
        if (const auto* command = std::get_if<UiCommand>(&event))
        {
            co_await view.handleAction(ui, *command);
        }
        else
        {
            EngineEvent tick{ };
            co_await view.advance(ui, tick);
        }
    }
    co_return view.result_;
}

bool MainScene::isEntrance(int x, int y)
{
    ensureDataLoaded();
    return std::ranges::any_of(Save::getInstance()->getSubMapInfos(), [=](const auto& scene)
                               {
                                   return x == scene->MainEntranceX1 && y == scene->MainEntranceY1
                                       || x == scene->MainEntranceX2 && y == scene->MainEntranceY2;
                               });
}

void MainScene::onEvent(EngineEvent& event)
{
    if ((event.type == EVENT_KEY_UP && event.key.key == K_TAB)
        || (event.type == EVENT_GAMEPAD_BUTTON_UP && event.gbutton.button == GAMEPAD_BUTTON_BACK))
    {
        commands_.publish({ UiCommand::Kind::Console });
    }
    else if (event.type == EVENT_GAMEPAD_BUTTON_UP && event.gbutton.button == GAMEPAD_BUTTON_START)
    {
        onCancel();
    }
}
