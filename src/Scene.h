#pragma once
#include "Camera.h"
#include "Point.h"
#include "RunNode.h"

//主地图，子场景，战斗场景均继承此类
class Scene : public RunNode
{
public:
    Scene();
    virtual ~Scene();

    virtual void draw() override {}

    virtual void dealEvent(EngineEvent& e) override {}

    virtual void onWindowResized() override
    {
        calViewRegion();
        RunNode::onWindowResized();
    }

    static const int TILE_W_0 = 18;    //小图块大小X基准
    static const int TILE_H_0 = 9;     //小图块大小Y基准
    static inline int TILE_W = 18;     //小图块大小X
    static inline int TILE_H = 9;      //小图块大小Y

    static void setTileScale(int scale)
    {
        TILE_W = TILE_W_0 * scale;
        TILE_H = TILE_H_0 * scale;
    }

    static bool isWallTile(int tile_number);

    int render_center_x_ = 0;
    int render_center_y_ = 0;

    //确定视野使用
    int view_width_region_ = 0;
    int view_sum_region_ = 0;

    void calViewRegion();

    int total_step_ = 0;                          //键盘走路的计数
    Keycode pre_pressed_ = K_UNKNOWN;             //键盘走路的上次按键
    double pre_pressed_ticks_ = 0;                //键盘走路的上次按键时间
    static inline double key_walk_delay_ = 20;    //键盘走路的延迟

    int man_x_, man_y_;
    int mouse_event_x_ = -1, mouse_event_y_ = -1;    //鼠标行路时的最终目标，可能为事件或者入口
    int cursor_x_ = 0, cursor_y_ = 0;
    int towards_ = 0;    //朝向，共用一个即可
    int step_ = 0;
    int man_pic_ = 0;

    int rest_time_ = 0;    //停止操作的时间

    int COORD_COUNT = 0;

    int first_step_delay_ = 5;

    void beginDrawScene() const { Engine::getInstance()->setRenderTarget("scene"); }

    void endDrawScene() const
    {
        Engine::getInstance()->renderTextureToMain("scene");
        Engine::getInstance()->setRenderMainTexture();
    }

    void setManPosition(int x, int y)
    {
        if (walking_)
        {
            way_que_.clear();
            setMouseEventPoint(-1, -1);
        }
        cancelWalking();
        man_x_ = x;
        man_y_ = y;
    }

    void getManPosition(int& x, int& y)
    {
        x = man_x_;
        y = man_y_;
    }

    void setManPic(int pic) { man_pic_ = pic; }

    void checkWalk(int x, int y, EngineEvent& e);    //一些公共部分，未完成

    Point getPositionOnRender(int x, int y, int view_x, int view_y);
    Point getPositionOnWindow(int x, int y, int view_x, int view_y);
    int calTowards(int x1, int y1, int x2, int y2);

    void setTowards(int t) { towards_ = t; }

    int calDistance(int x1, int y1, int x2, int y2) { return abs(x1 - x2) + abs(y1 - y2); }

    int calBlockTurn(int x, int y, int layer) { return 4 * (128 * (x + y) + x) + layer; }

    void changeTowardsByKey(Keycode key);
    int getTowardsByKey(Keycode key);
    int getTowardsByMouse(int mouse_x, int mouse_y);

    //获取面向一格的坐标
    static void getTowardsPosition(int x0, int y0, int tw, int* x1, int* y1);

    virtual bool canWalk(int x, int y) { return false; }

    virtual bool isOutScreen(int x, int y) { return false; }

    std::vector<Point> way_que_;    //栈(路径栈)

    Point getMousePosition(int mouse_x, int mouse_y, int view_x, int view_y);
    Point getMousePosition(int view_x, int view_y);
    void calCursorPosition(int x, int y);

    void FindWay(int Mx, int My, int Fx, int Fy);

    void lightScene();
    void darkScene();

    bool isOutLine(int x, int y);

    void setMouseEventPoint(int x, int y)
    {
        mouse_event_x_ = x;
        mouse_event_y_ = y;
    }

    Point getPositionOnWholeEarth(int x, int y);

    static void setKeyWalkDealy(double d)
    {
        key_walk_delay_ = d;
    }

    int walkingDuration() const;
    bool isWalking() const { return walking_; }
    void cancelWalking();
    void finishWalking();

protected:
    static Keycode walkKeyDown(const EngineEvent& event);
    Keycode heldWalkKey();
    std::vector<Color> wallLanternColors(int number, int x, int y, Point position, Point lamp, bool along_x);
    void renderLanternScene(Point position);
    // Walking maps can use Dragon's reference framing at either effect setting.
    int travel_width_ = 0;
    bool map_effects_drawn_ = false;
    void beginClassicMap();
    void drawTravelCursor(int viewX, int viewY, int elevation);
    virtual bool usesSmoothWalking() const { return false; }
    virtual void commitWalkingView() {}
    bool walking_ = false;
    Point walk_from_{ 0, 0 }, walk_to_{ 0, 0 }, walk_view_from_{ 0, 0 };
    double walk_started_ = 0, walk_duration_ = 0, walk_progress_ = 0;
    double walk_next_started_ = -1;
    bool beginWalking(int x, int y, int view_x, int view_y);
    bool updateWalking();
    Point getWalkOffset() const;
    Point getWalkingManOffset() const;
    Point getWalkingPositionOnRender(int x, int y, int view_x, int view_y);
    Point getWalkingPositionOnRender(int x, int y) { return getWalkingPositionOnRender(x, y, man_x_, man_y_); }
    Point getWalkingMousePosition(int mouse_x, int mouse_y, int view_x, int view_y);
    Point getWalkingMousePosition(int mouse_x, int mouse_y) { return getWalkingMousePosition(mouse_x, mouse_y, man_x_, man_y_); }

public:
    Camera camera_;    //镜头位置
};
