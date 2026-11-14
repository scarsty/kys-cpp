#pragma once
#include "Camera.h"
#include "Point.h"
#include "UiFlow.h"
#include "UiScreen.h"

struct SceneEntry
{
    int mapId{ };
    Point position{ };
    int facing{ };
    int event = -1;
};

// 主地圖與子場景共用的探索、移動及座標轉換。
class Scene : public UiScreen<int>
{
public:
    Scene();
    static constexpr int TILE_W = 36;
    static constexpr int TILE_H = 18;

    void setManPosition(int x, int y)
    {
        man_x_ = x;
        man_y_ = y;
    }

    void getManPosition(int& x, int& y) const
    {
        x = man_x_;
        y = man_y_;
    }

    void setTowards(int facing) { towards_ = facing; }

    int getTowards() const { return towards_; }

    static int calTowards(int x1, int y1, int x2, int y2);

    [[nodiscard]] UiTask<void> lightScene(UiFlow& ui);
    [[nodiscard]] UiTask<void> darkScene(UiFlow& ui);

    static void setKeyWalkDelay(double delay) { key_walk_delay_ = delay; }

protected:
    int render_center_x_{ }, render_center_y_{ };
    int view_width_region_{ }, view_sum_region_{ };
    int total_step_{ };
    double pre_pressed_ticks_{ };
    int man_x_{ }, man_y_{ };
    int mouse_event_x_ = -1, mouse_event_y_ = -1;
    int cursor_x_{ }, cursor_y_{ };
    int towards_{ };
    int step_{ };
    int man_pic_{ };
    int rest_time_{ };
    int COORD_COUNT{ };
    bool completed_{ };
    Camera camera_;
    std::vector<Point> way_que_;
    static inline double key_walk_delay_ = 20;
    static constexpr int first_step_delay_ = 5;

    void calViewRegion();

    void beginDrawScene() const { Engine::getInstance()->setRenderTarget("scene"); }

    void endDrawScene() const
    {
        Engine::getInstance()->renderTextureToMain("scene");
        Engine::getInstance()->setRenderMainTexture();
    }

    Point getPositionOnRender(int x, int y, int view_x, int view_y);
    Point getPositionOnWholeEarth(int x, int y);
    Point getMousePosition(int mouse_x, int mouse_y, int view_x, int view_y);
    Point getMousePosition(int view_x, int view_y);
    void calCursorPosition(int x, int y);
    static void renderMouseCursorFloor(int x, int y);

    Keycode readMovementKey();
    void changeTowardsByKey(Keycode key);
    static int getTowardsByKey(Keycode key);
    static void getTowardsPosition(int x0, int y0, int facing, int* x1, int* y1);

    static int calDistance(int x1, int y1, int x2, int y2) { return abs(x1 - x2) + abs(y1 - y2); }
    void setMouseEventPoint(int x, int y)
    {
        mouse_event_x_ = x;
        mouse_event_y_ = y;
    }

    bool isOutLine(int x, int y);
    virtual bool canWalk(int x, int y) = 0;
    void FindWay(int startX, int startY, int endX, int endY);

    virtual UiTask<void> advance(UiFlow ui) = 0;
    UiTask<void> runScene(UiFlow ui, UiTask<void> animation = boost::cobalt::noop{ });
    static UiTask<void> openConsole(UiFlow ui);

private:
    Keycode pre_pressed_ = K_UNKNOWN;
    UiTask<void> advanceScene(UiFlow ui);
};
