#include "Scene.h"
#include "DayNightSystem.h"
#include "MapEffects.h"
#include "GameUtil.h"
#include "TextureManager.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <queue>
#include <stdexcept>

Scene::Scene()
{
}

Scene::~Scene()
{
}

std::vector<Color> Scene::wallLanternColors(int number, int x, int y, Point position, Point lamp, bool along_x)
{
    auto ambient = DayNightSystem::getInstance()->getLighting().ambient_color;
    double man_x = man_x_, man_y = man_y_;
    if (walking_)
    {
        man_x += (walk_to_.x - man_x_) * walk_progress_;
        man_y += (walk_to_.y - man_y_) * walk_progress_;
    }
    auto texture = TextureManager::getInstance()->getTexture("smap", number);
    if (!texture)
    {
        LOG("Missing wall texture: {}\n", number);
        throw std::runtime_error("Missing wall texture");
    }
    texture->load();
    float left = float(position.x - texture->dx), top = float(position.y - texture->dy);
    std::vector<FPoint> corners{ { left, top }, { left + texture->w, top },
        { left + texture->w, top + texture->h }, { left, top + texture->h } };
    std::vector<Color> colors;
    for (auto corner : corners)
    {
        // Sample the wall plane rather than assigning one direction factor per tile.
        double along = (corner.x - position.x) / TILE_W;
        double dx = man_x - x, dy = man_y - y;
        if (along_x) { dx -= along; }
        else
        {
            dy += along;
        }
        double distance = std::hypot(dx, dy);
        double facing = 0;
        if (distance > 0) { facing = std::clamp((along_x ? dy : dx) / distance, 0.0, 1.0); }
        float t = std::clamp(1.0f - std::hypot(corner.x - lamp.x, corner.y - lamp.y) / (TILE_W * 8.0f), 0.0f, 1.0f);
        double light = t * t * (3 - 2 * t);
        auto channel = [&](uint8_t base, int warm)
        {
            // Compensate the later radial pass so only the local light is directional.
            double added = (std::max(int(base), warm) - base) * light;
            double total = base + added;
            if (total == 0) { return uint8_t(255); }
            return uint8_t(std::lround(255 * (base + added * facing) / total));
        };
        colors.push_back({ channel(ambient.r, 255), channel(ambient.g, 239), channel(ambient.b, 208), 255 });
    }
    return colors;
}

void Scene::beginClassicMap()
{
    auto engine = Engine::getInstance();
    if (travel_width_)
    {
        engine->createRenderedTexture("classic-map", render_center_x_ * 2, render_center_y_ * 2);
    }
    engine->setRenderTarget(travel_width_ ? "classic-map" : "scene");
}

void Scene::drawTravelCursor(int viewX, int viewY, int elevation)
{
    if (cursor_x_ < 0 || cursor_y_ < 0 || cursor_x_ >= COORD_COUNT || cursor_y_ >= COORD_COUNT) { return; }
    if (render_center_x_ <= 0 || render_center_y_ <= 0) { return; }
    auto cursor = TextureManager::getInstance()->getTexture("mmap", 1);
    if (!cursor) { return; }
    cursor->load();
    auto texture = cursor->getTexture();
    if (!texture) { return; }
    auto p = getWalkingPositionOnRender(cursor_x_, cursor_y_, viewX, viewY);
    auto renderer = Engine::getInstance()->getRenderer();
    int w, h;
    if (!SDL_GetCurrentRenderOutputSize(renderer, &w, &h)) { return; }
    const float sx = w / float(2 * render_center_x_), sy = h / float(2 * render_center_y_);
    // Apply the one-based KYS pivot before scaling the map into the viewport.
    SDL_FRect dst{ (p.x - cursor->dx + 4) * sx, (p.y - elevation * 4 - cursor->dy + 4) * sy,
        cursor->w * sx, cursor->h * sy };
    Engine::setColor(texture, { 255, 255, 255, 128 });
    SDL_RenderTexture(renderer, texture, nullptr, &dst);
}

void Scene::renderLanternScene(Point position)
{
    auto engine = Engine::getInstance();
    const char* name = travel_width_ ? "classic-map" : "scene";
    auto ambient = DayNightSystem::getInstance()->getLighting().ambient_color;
    if (ambient.r == 255 && ambient.g == 255 && ambient.b == 255)
    {
        engine->renderTextureToMain(name);
        return;
    }
    int w, h;
    engine->getAssistTextureSize(name, w, h);
    auto target = engine->getTexture("lantern-scene");
    int target_w = 0, target_h = 0;
    if (target) { engine->getTextureSize(target, target_w, target_h); }
    if (!target || target_w != w || target_h != h)
    {
        engine->createAssistTexture("lantern-scene", w, h);
    }
    if (!engine->getTexture("lantern-scene"))
    {
        LOG("Cannot create lantern scene texture: {}\n", SDL_GetError());
        throw std::runtime_error("Cannot create lantern scene texture");
    }
    engine->setRenderTarget("lantern-scene");
    engine->fillColor({ 0, 0, 0, 255 }, 0, 0, w, h, BLENDMODE_NONE);
    float radius = TILE_W * 8.0f;
    int spacing = std::max(1, TILE_W);
    int columns = (w + spacing - 1) / spacing;
    int rows = (h + spacing - 1) / spacing;
    std::vector<FPoint> points;
    std::vector<Color> colors;
    std::vector<int> indices;
    points.reserve((columns + 1) * (rows + 1));
    colors.reserve(points.capacity());
    indices.reserve(columns * rows * 6);
    for (int y = 0; y <= rows; y++)
    {
        for (int x = 0; x <= columns; x++)
        {
            float px = float(std::min(x * spacing, w));
            float py = float(std::min(y * spacing, h));
            float dx = px - position.x, dy = py - position.y;
            float t = std::clamp(1.0f - std::sqrt(dx * dx + dy * dy) / radius, 0.0f, 1.0f);
            float light = t * t * (3.0f - 2.0f * t);
            auto channel = [light](uint8_t base, int warm)
            {
                return uint8_t(std::lround(base + (std::max(int(base), warm) - base) * light));
            };
            points.push_back({ px, py });
            colors.push_back({ channel(ambient.r, 255), channel(ambient.g, 239), channel(ambient.b, 208), 255 });
            if (x < columns && y < rows)
            {
                int i = y * (columns + 1) + x;
                indices.insert(indices.end(), { i, i + 1, i + columns + 2, i, i + columns + 2, i + columns + 1 });
            }
        }
    }
    engine->renderTextureMesh(engine->getTexture(name), points, points, colors, indices);
    engine->renderTextureToMain("lantern-scene");
}

Point Scene::getWalkOffset() const
{
    int dx = walk_to_.x - walk_view_from_.x;
    int dy = walk_to_.y - walk_view_from_.y;
    return { int(std::lround(-(dx - dy) * TILE_W * walk_progress_)),
        int(std::lround(-(dx + dy) * TILE_H * walk_progress_)) };
}

Point Scene::getWalkingPositionOnRender(int x, int y, int view_x, int view_y)
{
    auto p = getPositionOnRender(x, y, view_x, view_y);
    if (walking_)
    {
        auto offset = getWalkOffset();
        p.x += offset.x;
        p.y += offset.y;
    }
    return p;
}

Point Scene::getWalkingMousePosition(int mouse_x, int mouse_y, int view_x, int view_y)
{
    if (walking_)
    {
        int w, h;
        Engine::getInstance()->getUISize(w, h);
        auto offset = getWalkOffset();
        mouse_x -= int(std::lround(offset.x * double(w) / (render_center_x_ * 2)));
        mouse_y -= int(std::lround(offset.y * double(h) / (render_center_y_ * 2)));
    }
    return getMousePosition(mouse_x, mouse_y, view_x, view_y);
}

int Scene::walkingDuration() const
{
    if (!usesSmoothWalking()) { return 0; }
    int mode = GameUtil::getInstance()->getInt("game", "smooth_walking", 2);
    const int durations[] = { 0, 33, 66, 150 };
    return durations[mode >= 0 && mode < 4 ? mode : 2];
}

void Scene::cancelWalking()
{
    walking_ = false;
    walk_progress_ = 0;
    walk_next_started_ = -1;
}

bool Scene::beginWalking(int x, int y, int view_x, int view_y)
{
    int duration = walkingDuration();
    if (walking_ || !duration || calDistance(man_x_, man_y_, x, y) != 1) { return false; }
    walk_from_ = { man_x_, man_y_ };
    walk_to_ = { x, y };
    walk_view_from_ = { view_x, view_y };
    double now = Engine::getInstance()->getTicks();
    walk_started_ = walk_next_started_ >= 0 ? std::max(now - duration, walk_next_started_) : now;
    walk_next_started_ = -1;
    walk_duration_ = duration;
    walk_progress_ = std::clamp((now - walk_started_) / walk_duration_, 0.0, 1.0);
    walking_ = true;
    return true;
}

Point Scene::getWalkingManOffset() const
{
    int dx = walk_to_.x - walk_from_.x, dy = walk_to_.y - walk_from_.y;
    return { int(std::lround((dx - dy) * TILE_W * walk_progress_)),
        int(std::lround((dx + dy) * TILE_H * walk_progress_)) };
}

void Scene::finishWalking()
{
    if (!walking_) { return; }
    if (man_x_ == walk_from_.x && man_y_ == walk_from_.y)
    {
        man_x_ = walk_to_.x;
        man_y_ = walk_to_.y;
        commitWalkingView();
    }
    cancelWalking();
}

bool Scene::updateWalking()
{
    if (!walking_) { return false; }
    if (man_x_ != walk_from_.x || man_y_ != walk_from_.y)
    {
        cancelWalking();
        return false;
    }
    walk_progress_ = std::clamp((Engine::getInstance()->getTicks() - walk_started_) / walk_duration_, 0.0, 1.0);
    if (walk_progress_ < 1) { return false; }
    double next = walk_started_ + walk_duration_;
    finishWalking();
    walk_next_started_ = next;
    return true;
}

bool Scene::isWallTile(int tile_number)
{
    return (tile_number >= 701 && tile_number <= 1139)
        || (tile_number >= 1410 && tile_number <= 1436)
        || (tile_number >= 1505 && tile_number <= 1621)
        || (tile_number >= 1816 && tile_number <= 1849)
        || (tile_number >= 2116 && tile_number <= 2144)
        || (tile_number >= 2184 && tile_number <= 2285);
}

void Scene::calViewRegion()
{
    Engine::getInstance()->getAssistTextureSize("scene", render_center_x_, render_center_y_);
    if (travel_width_)
    {
        auto size = MapEffects::travelSize(travel_width_);
        render_center_x_ = size.x * 4;
        render_center_y_ = size.y * 4;
    }
    render_center_x_ /= 2;
    render_center_y_ /= 2;
    view_width_region_ = render_center_x_ / TILE_W / 2 + 3;
    view_sum_region_ = render_center_y_ / TILE_H + 2;
}

void Scene::checkWalk(int x, int y, EngineEvent& e)
{
}

//后面两个参数是当前屏幕中心位置的游戏坐标，通常是人的坐标
Point Scene::getPositionOnRender(int x, int y, int view_x, int view_y)
{
    Point p;
    x = x - view_x;
    y = y - view_y;
    p.x = -y * TILE_W + x * TILE_W + render_center_x_;
    p.y = y * TILE_H + x * TILE_H + render_center_y_;
    return p;
}

//后面两个参数同上，一些情况下窗口尺寸和渲染尺寸不同
Point Scene::getPositionOnWindow(int x, int y, int view_x, int view_y)
{
    auto p = getPositionOnRender(x, y, view_x, view_y);
    int w, h;
    Engine::getInstance()->getUISize(w, h);
    p.x = p.x * w / render_center_x_ / 2;
    p.y = p.y * h / render_center_y_ / 2;
    return p;
}

//角色处于x1，y1，朝向x2，y2时，脸的方向
int Scene::calTowards(int x1, int y1, int x2, int y2)
{
    int d1, d2, dm;
    d1 = y2 - y1;
    d2 = x2 - x1;
    dm = abs(d1) - abs(d2);
    if ((d1 != 0) || (d2 != 0))
    {
        if (dm >= 0)
        {
            if (d1 < 0)
            {
                return Towards_RightUp;
            }
            else
            {
                return Towards_LeftDown;
            }
        }
        else
        {
            if (d2 < 0)
            {
                return Towards_LeftUp;
            }
            else
            {
                return Towards_RightDown;
            }
        }
    }
    return Towards_None;
}

namespace
{
constexpr struct WalkBinding
{
    Keycode arrow, letter;
    int button, towards;
} walk_bindings[] = {
    { K_LEFT, K_A, GAMEPAD_BUTTON_DPAD_LEFT, Towards_LeftUp },
    { K_DOWN, K_S, GAMEPAD_BUTTON_DPAD_DOWN, Towards_LeftDown },
    { K_RIGHT, K_D, GAMEPAD_BUTTON_DPAD_RIGHT, Towards_RightDown },
    { K_UP, K_W, GAMEPAD_BUTTON_DPAD_UP, Towards_RightUp },
};
}

Keycode Scene::walkKeyDown(const EngineEvent& event)
{
    for (auto& binding : walk_bindings)
    {
        if (event.type == EVENT_KEY_DOWN && (event.key.key == binding.arrow || event.key.key == binding.letter)) { return binding.arrow; }
        if (event.type == EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button == binding.button) { return binding.arrow; }
    }
    return K_UNKNOWN;
}

Keycode Scene::heldWalkKey()
{
    auto engine = Engine::getInstance();
    auto x = engine->gameControllerGetAxis(GAMEPAD_AXIS_LEFTX);
    auto y = engine->gameControllerGetAxis(GAMEPAD_AXIS_LEFTY);
    if (std::abs(x) < 10000) { x = 0; }
    if (std::abs(y) < 10000) { y = 0; }
    int towards = realTowardsToFaceTowards({ float(x), float(y) });
    Keycode pressed = K_UNKNOWN;
    for (auto& binding : walk_bindings)
    {
        if (towards == binding.towards) { pressed = binding.arrow; }
    }
    for (auto& binding : walk_bindings)
    {
        if (engine->gameControllerGetButton(binding.button)) { pressed = binding.arrow; }
    }
    for (auto& binding : walk_bindings)
    {
        if (engine->checkKeyPress(binding.letter)) { pressed = binding.arrow; }
    }
    for (Keycode key = K_RIGHT; key <= K_UP; ++key)
    {
        if (key != pre_pressed_ && engine->checkKeyPress(key)) { pressed = key; }
    }
    if (!pressed && engine->checkKeyPress(pre_pressed_)) { pressed = pre_pressed_; }
    pre_pressed_ = pressed;
    return pressed;
}

void Scene::changeTowardsByKey(Keycode key)
{
    int tw = getTowardsByKey(key);
    if (tw != Towards_None)
    {
        towards_ = tw;
    }
}

int Scene::getTowardsByKey(Keycode key)
{
    for (auto& binding : walk_bindings)
    {
        if (key == binding.arrow) { return binding.towards; }
    }
    return Towards_None;
}

int Scene::getTowardsByMouse(int mouse_x, int mouse_y)
{
    int w, h;
    Engine::getInstance()->getWindowSize(w, h);
    mouse_x = mouse_x * render_center_x_ * 2 / w;
    mouse_y = mouse_y * render_center_y_ * 2 / h;
    if (mouse_x < render_center_x_ && mouse_y < render_center_y_)
    {
        return Towards_LeftUp;
    }
    if (mouse_x < render_center_x_ && mouse_y > render_center_y_)
    {
        return Towards_LeftDown;
    }
    if (mouse_x > render_center_x_ && mouse_y < render_center_y_)
    {
        return Towards_RightUp;
    }
    if (mouse_x > render_center_x_ && mouse_y > render_center_y_)
    {
        return Towards_RightDown;
    }
    return Towards_None;
}

void Scene::getTowardsPosition(int x0, int y0, int tw, int* x1, int* y1)
{
    if (tw == Towards_None)
    {
        return;
    }
    *x1 = x0;
    *y1 = y0;
    switch (tw)
    {
    case Towards_LeftUp:
        (*x1)--;
        break;
    case Towards_RightDown:
        (*x1)++;
        break;
    case Towards_RightUp:
        (*y1)--;
        break;
    case Towards_LeftDown:
        (*y1)++;
        break;
    }
}

//从鼠标的位置反推出在游戏地图上的坐标
Point Scene::getMousePosition(int mouse_x, int mouse_y, int view_x, int view_y)
{
    int w, h;
    Engine::getInstance()->getUISize(w, h);
    double mouse_x1 = mouse_x * render_center_x_ * 2.0 / w;
    double mouse_y1 = mouse_y * render_center_y_ * 2.0 / h;
    // 从菱形中心换算到上顶点，和移动、攻击范围的高亮使用同一基准。
    const auto center = map_effects_drawn_ ? MapEffects::groundCenter() : Point{ 0, -TILE_H };
    mouse_x1 -= center.x;
    mouse_y1 += TILE_H - center.y;

    Point p;
    p.x = ((mouse_x1 - render_center_x_) / TILE_W + (mouse_y1 - render_center_y_) / TILE_H) / 2 + view_x;
    p.y = ((-mouse_x1 + render_center_x_) / TILE_W + (mouse_y1 - render_center_y_) / TILE_H) / 2 + view_y;
    return p;
}

Point Scene::getMousePosition(int view_x, int view_y)
{
    int mouse_x, mouse_y;
    Engine::getInstance()->getMouseStateInStartWindow(mouse_x, mouse_y);
    return getMousePosition(mouse_x, mouse_y, view_x, view_y);
}

void Scene::calCursorPosition(int x, int y)
{
    //光标的位置
    auto p = getMousePosition(x, y);
    cursor_x_ = p.x;
    cursor_y_ = p.y;
}

//A*
void Scene::FindWay(int Mx, int My, int Fx, int Fy)
{
    struct PointAStar : public Point
    {
        PointAStar() {}

        PointAStar(int _x, int _y) :
            Point(_x, _y) {}

        ~PointAStar() {}

    private:
        int step = 0, f = 0;
        PointAStar* parent = nullptr;

    public:
        //g: step, h: distance between current and final points
        //controlled by coefficients
        void calF(int Fx, int Fy) { f = step + 2 * (abs(x - Fx) + abs(y - Fy)); }

        PointAStar* getParent() { return parent; }

        void setParent(PointAStar* p)
        {
            parent = p;
            step = p->step + 1;
        }

        class Compare
        {
        public:
            bool operator()(PointAStar* point1, PointAStar* point2) { return point1->f > point2->f; }
        };
    };

    way_que_.clear();
    std::map<std::pair<int, int>, PointAStar> point_map;                                    //已经访问过的点的指针(关闭列表)
    Point dirs[4] = { { 1, 0 }, { 0, -1 }, { 0, 1 }, { -1, 0 } };                           //四个方向
    std::priority_queue<PointAStar*, std::vector<PointAStar*>, PointAStar::Compare> que;    //最小优先级队列(开启列表)
    //RandomDouble rand;

    PointAStar begin_point(Mx, My);
    begin_point.calF(Fx, Fy);
    point_map[{ Mx, My }] = begin_point;
    que.push(&begin_point);

    int s_num = 0;
    while (!que.empty() && s_num <= 4096)
    {
        auto t = que.top();    //选择目前最好的点
        que.pop();
        s_num++;
        if (t->x == Fx && t->y == Fy)
        {
            way_que_.push_back(*t);
            while (t->getParent())
            {
                way_que_.push_back(*t);
                t = t->getParent();
            }
            break;
        }
        else
        {
            for (int i = 0; i < 4; i++)
            {
                int x = t->x + dirs[i].x, y = t->y + dirs[i].y;
                if ((canWalk(x, y) || x == Fx && y == Fy) && point_map.count({ x, y }) == 0)
                {
                    auto& point_ref = point_map[{ x, y }] = PointAStar(x, y);
                    point_ref.setParent(t);
                    point_ref.calF(Fx, Fy);
                    que.push(&point_ref);
                }
            }
        }
    }
    //LOG("Found a way in {} times, {} steps\n", s_num, way_que_.size());
}

void Scene::lightScene()
{
    for (int i = 10; i >= 0; i--)
    {
        if (exit_)
        {
            break;
        }
        auto fill = [&](void*) -> void
        {
            uint8_t alpha = GameUtil::clamp(i * 25, 0, 255);
            Engine::getInstance()->fillColor({ 0, 0, 0, alpha }, 0, 0, -1, -1);
        };
        drawAndPresent(1, fill);
    }
}

void Scene::darkScene()
{
    for (int i = 0; i <= 10; i++)
    {
        if (exit_)
        {
            break;
        }
        auto fill = [&](void*) -> void
        {
            uint8_t alpha = GameUtil::clamp(i * 25, 0, 255);
            Engine::getInstance()->fillColor({ 0, 0, 0, alpha }, 0, 0, -1, -1);
        };
        drawAndPresent(1, fill);
    }
}

bool Scene::isOutLine(int x, int y)
{
    return (x < 0 || x >= COORD_COUNT || y < 0 || y >= COORD_COUNT);
}

Point Scene::getPositionOnWholeEarth(int x, int y)
{
    auto p = getPositionOnRender(x, y, 0, 0);
    p.x += COORD_COUNT * TILE_W - render_center_x_;
    p.y += 2 * TILE_H - render_center_y_;    //这里多加了2个TILE_H，使坐标0也画完整
    //p.y -= render_center_y_;
    return p;
}
