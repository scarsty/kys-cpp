#pragma once
#include "Engine.h"
#include "UiTask.h"
#include "UiActions.h"
#include <functional>
#include <memory>
#include <vector>

class UiFlow;

//游戏执行和绘制的基础类，凡需要显示画面或者处理事件的，均继承自此
//为了避免纠结，子类全部使用共享指针
class RunNode : public std::enable_shared_from_this<RunNode>
{
private:
    friend class UiSession;
    friend class UiFlow;
    UiActionScope* scope_{};
    UiFlow* flow_{};
    static double global_prev_present_ticks_;
    std::uint64_t lastUpdate_{};

protected:
    UiFlow& flow() const { assert(flow_); return *flow_; }
    std::vector<std::shared_ptr<RunNode>> childs_;
    bool visible_ = true;
    int result_ = -1;
    int full_window_ = 0;    //不为0时表示当前画面为起始层，此时低于本层的将不予显示，节省资源
    bool exit_ = false;      //子类的过程中设此值为true，即表示下一个循环将退出
    bool running_ = false;

    int stay_frame_ = -1;
    int current_frame_ = 0;

    int dark_ = 0;    //不为0时表示画上一层半透明黑

protected:
    int x_ = 0;
    int y_ = 0;
    int w_ = 0;
    int h_ = 0;

    int active_child_ = -1;

    int tag_;

    static int render_message_;

    int deal_event_ = 1;

public:
    virtual ~RunNode() = default;

    virtual void onWindowResized();
    virtual void onInputFocus(bool) {}

    static int getShowTimes();

    static void setRenderMessage(int m) { render_message_ = m; }

    void addChild(std::shared_ptr<RunNode> element);
    void addChild(std::shared_ptr<RunNode> element, int x, int y);

    template <typename T>
    std::shared_ptr<T> addChild()
    {
        auto p = std::make_shared<T>();
        addChild(p);
        return p;
    }

    template <typename T>
    std::shared_ptr<T> addChild(int x, int y)
    {
        auto p = std::make_shared<T>();
        addChild(p, x, y);
        return p;
    }

    std::shared_ptr<RunNode> getChild(int i) { return childs_[i]; }

    std::vector<std::shared_ptr<RunNode>>& getChilds() { return childs_; }

    int getChildCount() { return childs_.size(); }

    void removeChild(std::shared_ptr<RunNode> element);
    void clearChilds();

    void setPosition(int x, int y);

    void setSize(int w, int h)
    {
        w_ = w;
        h_ = h;
    }

    void getPosition(int& x, int& y)
    {
        x = x_;
        y = y_;
    }

    void getSize(int& w, int& h)
    {
        w = w_;
        h = h_;
    }

    bool inSide(int x, int y)
    {
        if (visible_ == false) { return false; }
        int ux = 0, uy = 0;
        if (!Engine::getInstance()->windowToUISpace(x, y, ux, uy, false))
        {
            return false;
        }
        return ux > x_ && ux < x_ + w_ && uy > y_ && uy < y_ + h_;
    }

    bool mouseIn()
    {
        int x, y;
        Engine::getInstance()->getMouseState(x, y);
        return inSide(x, y);
    }

    bool inSideInStartWindow(int x, int y)
    {
        if (visible_ == false) { return false; }
        return x > x_ && x < x_ + w_ && y > y_ && y < y_ + h_;
    }

    int getResult() { return result_; }

    void setResult(int r) { result_ = r; }

    bool getVisible() { return visible_; }

    void setVisible(bool v) { visible_ = v; }

    void setDealEvent(int d) { deal_event_ = d; }

    void setIsDark(int d) { dark_ = d; }

    //状态
    enum State
    {
        NodeNormal,
        NodePass,
        NodePress,
    };

    enum Direct
    {
        DIrectNone,
        DirectLeft,
        DirectUp,
        DirectRight,
        DirectDown,
    };

    int state_ = NodeNormal;

    int getState() { return state_; }

    void setState(int s) { state_ = s; }

    int getTag() { return tag_; }

    void setTag(int t) { tag_ = t; }

    void setAllChildState(int s);
    void setAllChildVisible(bool v);

    int findNextVisibleChild(int i0, Direct direct);
    int findFristVisibleChild();

    void setExit(bool e)
    {
        exit_ = e;
        if (e && scope_) scope_->close();
    }

    bool isRunning() { return running_; }

    void exitWithResult(int r)
    {
        result_ = r;
        setExit(true);
    }

    int getActiveChildIndex() { return active_child_; }

    void forceActiveChild();

    void forceActiveChild(int index)
    {
        active_child_ = index;
        forceActiveChild();
    }

    void checkActiveToResult();

    virtual void backRun() {}    //节点在root中就运行，可以放入总计数器

    virtual void draw() {}    //如何画本节点

    virtual void onInput(EngineEvent&, UiActions&) {}
    virtual void onBusyInput(EngineEvent&) {}
    virtual void onTick(UiActions&) {}

    template<class Factory> void defer(UiActions& actions, Factory factory)
    {
        actions.add([keepAlive = shared_from_this(), factory = std::move(factory)] { return factory(); });
    }

    virtual UiTask<void> onEntrance() { return boost::cobalt::noop{}; }    //进入本节点的事件，例如亮屏等

    virtual void onExit() {}    //离开本节点的事件，例如黑屏等

    virtual void onConfirm(UiActions&, UiFlow&) {}    //按下回车或鼠标左键的事件，子类视情况继承或者留空

    virtual void onPressedCancel() {}    //按下esc或鼠标右键的事件，子类视情况继承或者留空

    void setStayFrame(int s) { stay_frame_ = s; }

    bool isPressOK(EngineEvent& e);

    bool isPressCancel(EngineEvent& e);

private:

    static void present();
    void checkFrame();
    void drawSelfChilds();
    void routeInput(EngineEvent& event, UiActions& actions, UiFlow& ui);
    void tickControls(UiActions& actions);
    void backRunSelfChilds(std::uint64_t tick);
    int checkChildState();
    void checkSelfState(EngineEvent& e);
public:

    //每个节点应自行定义返回值，
    //需要普通退出功能的子节点，请使用下面两个宏，如退出的形式不同请自行实现
    //注意子类的子类可能会出现继承关系，需视情况处理
#define DEFAULT_OK_EXIT \
    void onConfirm(UiActions&, UiFlow&) override { exitWithResult(0); }
#define DEFAULT_CANCEL_EXIT \
    virtual void onPressedCancel() override { exitWithResult(-1); }
};
