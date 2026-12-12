#include "Scene.h"
#include "Console.h"
#include "GameUtil.h"
#include "Engine.h"
#include "UIRenderer.h"
#include "UiFlow.h"
#include <array>
#include <map>
#include <queue>

Scene::Scene()
{
    setBackgroundPolicy(UiBackground::None);
}

void Scene::calViewRegion()
{
    Engine::getInstance()->getAssistTextureSize("scene", render_center_x_, render_center_y_);
    render_center_x_ /= 2;
    render_center_y_ /= 2;
    view_width_region_ = render_center_x_ / TILE_W / 2 + 3;
    view_sum_region_ = render_center_y_ / TILE_H + 2;
}

// The last two parameters are the map coordinates at screen center (typically the player's position).
Point Scene::getPositionOnRender(int x, int y, int view_x, int view_y)
{
    Point p;
    x = x - view_x;
    y = y - view_y;
    p.x = -y * TILE_W + x * TILE_W + render_center_x_;
    p.y = y * TILE_H + x * TILE_H + render_center_y_;
    return p;
}

// Facing direction for a character at (x1, y1) looking toward (x2, y2).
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
    int tw = Towards_None;
    switch (key)
    {
    case K_LEFT:
        tw = Towards_LeftUp;
        break;
    case K_RIGHT:
        tw = Towards_RightDown;
        break;
    case K_UP:
        tw = Towards_RightUp;
        break;
    case K_DOWN:
        tw = Towards_LeftDown;
        break;
    }
    return tw;
}

Keycode Scene::readMovementKey()
{
    auto* engine = Engine::getInstance();
    Keycode pressed = K_UNKNOWN;
    auto axisX = engine->gameControllerGetAxis(GAMEPAD_AXIS_LEFTX);
    auto axisY = engine->gameControllerGetAxis(GAMEPAD_AXIS_LEFTY);
    if (abs(axisX) < 10000)
    {
        axisX = 0;
    }
    if (abs(axisY) < 10000)
    {
        axisY = 0;
    }
    if (axisX || axisY)
    {
        switch (realTowardsToFaceTowards({ float(axisX), float(axisY) }))
        {
        case Towards_LeftUp: pressed = K_LEFT; break;
        case Towards_LeftDown: pressed = K_DOWN; break;
        case Towards_RightDown: pressed = K_RIGHT; break;
        case Towards_RightUp: pressed = K_UP; break;
        }
    }

    for (const auto [button, key] : {
             std::pair{ GAMEPAD_BUTTON_DPAD_LEFT, K_LEFT },
             { GAMEPAD_BUTTON_DPAD_DOWN, K_DOWN },
             { GAMEPAD_BUTTON_DPAD_RIGHT, K_RIGHT },
             { GAMEPAD_BUTTON_DPAD_UP, K_UP } })
    {
        if (engine->gameControllerGetButton(button))
        {
            pressed = key;
        }
    }
    for (const auto [key, direction] : {
             std::pair{ K_A, K_LEFT }, { K_S, K_DOWN }, { K_D, K_RIGHT }, { K_W, K_UP } })
    {
        if (engine->checkKeyPress(key))
        {
            pressed = direction;
        }
    }
    for (auto key = int(K_RIGHT); key <= int(K_UP); ++key)
    {
        if (key != pre_pressed_ && engine->checkKeyPress(key))
        {
            pressed = key;
        }
    }
    if (pressed == K_UNKNOWN && engine->checkKeyPress(pre_pressed_))
    {
        pressed = pre_pressed_;
    }
    pre_pressed_ = pressed;
    return pressed;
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

// Convert screen mouse coordinates back to map coordinates.
Point Scene::getMousePosition(UiPoint mouse, int view_x, int view_y)
{
    int w, h;
    Engine::getInstance()->getUISize(w, h);
    const int mouse_x = static_cast<int>(mouse.x);
    const int mouse_y = static_cast<int>(mouse.y);
    double mouse_x1 = mouse_x * render_center_x_ * 2.0 / w;
    double mouse_y1 = mouse_y * render_center_y_ * 2.0 / h;

    //mouse_x1 += TILE_W;
    mouse_y1 += TILE_H * 2;

    const double tileX = (mouse_x1 - render_center_x_) / TILE_W;
    const double tileY = (mouse_y1 - render_center_y_) / TILE_H;
    return {
        static_cast<int>((tileX + tileY) / 2 + view_x),
        static_cast<int>((-tileX + tileY) / 2 + view_y),
    };
}

Point Scene::getMousePosition(int view_x, int view_y)
{
    const auto pointer = PointerInput::instance().logicalPointerUiPosition();
    return getMousePosition(pointer, view_x, view_y);
}

void Scene::renderMouseCursorFloor(int x, int y)
{
    const float cx = static_cast<float>(x);
    const float cy = static_cast<float>(y - TILE_H + 2);
    // Draw a hollow isometric diamond outline matching classic smap/1 without filling the tile interior.
    constexpr float outerW = static_cast<float>(TILE_W);
    constexpr float outerH = static_cast<float>(TILE_H);
    constexpr float borderX = 4.0f;
    constexpr float borderY = 2.0f;
    constexpr float innerW = outerW - borderX;
    constexpr float innerH = outerH - borderY;
    constexpr SDL_FColor outline{0.92f, 0.56f, 0.40f, 0.72f};
    const std::array<SDL_Vertex, 8> vertices{{
        {{cx, cy - outerH}, outline, {}}, {{cx + outerW, cy}, outline, {}},
        {{cx, cy + outerH}, outline, {}}, {{cx - outerW, cy}, outline, {}},
        {{cx, cy - innerH}, outline, {}}, {{cx + innerW, cy}, outline, {}},
        {{cx, cy + innerH}, outline, {}}, {{cx - innerW, cy}, outline, {}},
    }};
    constexpr std::array<int, 24> indices{{
        0, 1, 5, 0, 5, 4,
        1, 2, 6, 1, 6, 5,
        2, 3, 7, 2, 7, 6,
        3, 0, 4, 3, 4, 7,
    }};
    Engine::getInstance()->renderColoredMesh(vertices, indices);
}

void Scene::calCursorPosition(int x, int y)
{
    // Cursor position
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
    std::map<std::pair<int, int>, PointAStar> point_map;                                    // Visited nodes (closed set)
    Point dirs[4] = { { 1, 0 }, { 0, -1 }, { 0, 1 }, { -1, 0 } };                           // Four cardinal directions
    std::priority_queue<PointAStar*, std::vector<PointAStar*>, PointAStar::Compare> que;    // Min-priority queue (open set)
    //RandomDouble rand;

    PointAStar begin_point(Mx, My);
    begin_point.calF(Fx, Fy);
    point_map[{ Mx, My }] = begin_point;
    que.push(&begin_point);

    int s_num = 0;
    while (!que.empty() && s_num <= 4096)
    {
        auto t = que.top();    // Pick the best candidate node
        que.pop();
        s_num++;
        if (t->x == Fx && t->y == Fy)
        {
            while (t->getParent())
            {
                way_que_.push_back(*t);
                t = t->getParent();
            }
            if (way_que_.empty())
            {
                way_que_.push_back(*t);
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

bool Scene::isOutLine(int x, int y)
{
    return (x < 0 || x >= COORD_COUNT || y < 0 || y >= COORD_COUNT);
}

Point Scene::getPositionOnWholeEarth(int x, int y)
{
    auto p = getPositionOnRender(x, y, 0, 0);
    p.x += COORD_COUNT * TILE_W - render_center_x_;
    p.y += 2 * TILE_H - render_center_y_;    // Add 2 * TILE_H so coordinate 0 renders without clipping.
    //p.y -= render_center_y_;
    return p;
}

UiTask<void> Scene::openConsole(UiFlow ui)
{
    Console console;
    co_await console.run(ui);
}

UiTask<void> Scene::runScene(UiFlow ui, UiTask<void> animation)
{
    co_await boost::cobalt::join(advanceScene(ui), std::move(animation));
}

UiTask<void> Scene::advanceScene(UiFlow ui)
{
    while (!completed_)
    {
        co_await ui.nextAnimationTick();
        if (ui.ownsInput(*this) && !actionRunning())
        {
            co_await advance(ui);
        }
    }
    co_await complete(-1);
}
