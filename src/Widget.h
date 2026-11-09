#pragma once
#include "Engine.h"
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#define CONNECT(a, b) a##b

// 視覺控制項：只管理繪製、包含關係與同步輸入，不啟動介面流程。
class Widget
{
    friend class UiSession;
    friend class UiPresentation;

public:
    enum class PointerResult
    {
        Ignored,
        Handled,
        Captured,
        Released,
    };

protected:
    template <class Handler>
    static std::optional<std::pair<std::size_t, PointerResult>> routePointerEventPath(
        std::size_t count,
        Handler&& handler)
    {
        for (std::size_t index = 0; index < count; ++index)
        {
            const auto result = handler(index);
            if (result != PointerResult::Ignored)
            {
                return std::pair{ index, result };
            }
        }
        return std::nullopt;
    }

private:
    static double global_prev_present_ticks_;
    static double refresh_interval_;
    static uint64_t ownership_epoch_;
    static unsigned traversal_depth_;
    static std::vector<std::shared_ptr<Widget>> retired_widgets_;
    struct Traversal
    {
        Traversal();
        ~Traversal();
    };
    std::uint64_t tree_revision_{ };
    void treeChanged();
    static inline Widget* input_root_{ };
    static Widget* pointer_capture_;
    static PointerIdentity pointer_capture_identity_;
    static Widget* pointer_activation_owner_;
    static PointerActivationSequence pointer_activation_sequence_;
    Widget* parent_{ };
    void resetInteraction();
    void resetPointerState();

private:
    double prev_present_ticks_ = 0;

protected:
    std::vector<std::shared_ptr<Widget>> childs_;
    bool visible_ = true;
    int full_window_ = 0;    //不为0时表示当前画面为起始层，此时低于本层的将不予显示，节省资源

    int stay_frame_ = -1;
    int current_frame_ = 0;

    int dark_ = 0;    //不为0时表示画上一层半透明黑

protected:
    int x_ = 0;
    int y_ = 0;
    int w_ = 0;
    int h_ = 0;

    int active_child_ = -1;

    int tag_{ };

    static int render_message_;

    int deal_event_ = 1;

    static void invalidatePointerOwnership();
    virtual void onToggleFullscreen();

public:
    void dispatchInput(EngineEvent& event);
    void dispatchPointerEvent(PointerEvent event);
    void dispatchTextEvent(EngineEvent& event);
    virtual void onTextEdited()
    {
    }
    void tickInputState();
    virtual std::optional<SDL_Rect> textInputArea() const
    {
        return { };
    }
    virtual Widget* textInputTarget();

    Widget()
    {
    }

    virtual ~Widget();

    static void setRefreshInterval(double i)
    {
        refresh_interval_ = i;
    }

    static double getRefreshInterval()
    {
        return refresh_interval_;
    }

    static int getShowTimes()
    {
        return global_prev_present_ticks_ / refresh_interval_;
    }

    static void setRenderMessage(int m)
    {
        render_message_ = m;
    }

    void addChild(std::shared_ptr<Widget> element);
    void addChild(std::shared_ptr<Widget> element, int x, int y);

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

    std::shared_ptr<Widget> getChild(int i)
    {
        return childs_[i];
    }

    const std::vector<std::shared_ptr<Widget>>& getChilds() const
    {
        return childs_;
    }

    int getChildCount()
    {
        return childs_.size();
    }

    void removeChild(std::shared_ptr<Widget> element);
    void clearChilds();
    void replaceChild(std::size_t index, std::shared_ptr<Widget> child);
    Widget* parent() const
    {
        return parent_;
    }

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
        if (visible_ == false)
        {
            return false;
        }
        int w, h;
        int w1, h1;
        Engine::getInstance()->getWindowSize(w, h);
        Engine::getInstance()->getUISize(w1, h1);
        x = x * w1 / w;
        y = y * h1 / h;
        return x > x_ && x < x_ + w_ && y > y_ && y < y_ + h_;
    }

    bool mouseIn()
    {
        const auto position = PointerInput::instance().logicalPointerUiPosition();
        return inSideUi(position.x, position.y);
    }

    bool inSideInStartWindow(int x, int y)
    {
        if (visible_ == false)
        {
            return false;
        }
        return x > x_ && x < x_ + w_ && y > y_ && y < y_ + h_;
    }

    bool inSideUi(float x, float y) const
    {
        return visible_ && x > x_ && x < x_ + w_ && y > y_ && y < y_ + h_;
    }

    bool getVisible()
    {
        return visible_;
    }

    void setVisible(bool v);

    void setDealEvent(int d)
    {
        deal_event_ = d;
    }

    void setIsDark(int d)
    {
        dark_ = d;
    }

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

    int getState()
    {
        return state_;
    }

    void setState(int s)
    {
        state_ = s;
    }

    int getTag()
    {
        return tag_;
    }

    void setTag(int t)
    {
        tag_ = t;
    }

    //static void clearEvent(BP_Event& e) { e.type = BP_FIRSTEVENT; }

    void setAllChildState(int s);
    void setAllChildVisible(bool v);

    int findNextVisibleChild(int i0, Direct direct);
    int findFristVisibleChild();

    bool isInputOwner() const
    {
        return input_root_ == this;
    }

    int getActiveChildIndex()
    {
        return active_child_;
    }

    void forceActiveChild();

    void forceActiveChild(int index)
    {
        active_child_ = index;
        forceActiveChild();
    }

    //通常来说，部分与操作无关的逻辑放入draw和dealEvent都问题不大，但是建议draw中仅有绘图相关的操作

    virtual void backRun()
    {
    }    // 已呈現時每幀更新視覺狀態

    virtual void onPresentation()
    {
    }
    virtual void layout()
    {
    }
    virtual void draw()
    {
    }    //如何画本节点

    // 可在所有圖層繪製完成後補畫的最上層內容，例如場景 HUD 提示。
    virtual void drawTopmostOverlay()
    {
    }

    virtual void onEvent(EngineEvent& e)
    {
        return;
    }    //处理事件，会一直执行，相当于主循环体

    virtual void onInputStateTick()
    {
    }

    virtual void onPassiveEvent(EngineEvent& e)
    {
        return;
    }    //处理事件，执行模式和动画模式都会被执行，可用于制动

    virtual PointerResult onPointerEvent(const PointerEvent& event);

    virtual void onTouchSample(const TouchSample& sample)
    {
    }

    virtual void onPointerInputReset()
    {
    }

    virtual TouchPolicy touchPolicy() const
    {
        return TouchPolicy::PrimaryPointer;
    }

    virtual PointerActivationScope pointerActivationScope() const
    {
        return PointerActivationScope::HitTargetOnly;
    }

    virtual uint64_t controlLayoutRevision() const
    {
        return 0;
    }
    auto interactionRevision() const
    {
        return std::pair{ tree_revision_, controlLayoutRevision() };
    }

    virtual bool onConfirm()
    {
        return false;
    }    //按下回车或鼠标左键的事件，子类视情况继承或者留空

    virtual bool onCancel()
    {
        return false;
    }    // 按下 Esc 的事件，子類視情況覆寫或留空

    virtual bool onContextMenu()
    {
        return onCancel();
    }    // 滑鼠右鍵或行動版選單按鈕，預設沿用取消操作

    void setStayFrame(int s)
    {
        stay_frame_ = s;
    }

    bool isPressOK(EngineEvent& e);

    bool isPressCancel(EngineEvent& e);

    bool isPressContextMenu(EngineEvent& e);

private:
    struct RoutedPointerEvent
    {
        Widget* target{ };
        PointerResult result{ };
    };

    void drawSelfChilds(const std::function<void()>& scrim);
    void layoutSelfChilds();
    bool checkStateSelfChilds(EngineEvent& e, bool check_event = false);
    void backRunSelfChilds();
    Widget* findPointerTarget(SDL_FPoint uiPoint);
    bool collectPointerTargetPath(
        Widget* target,
        std::vector<Widget*>& path);
    std::optional<RoutedPointerEvent> routePointerEventToAncestors(
        Widget* target,
        const PointerEvent& event);
    bool notifyPointerActivationPath(Widget* target);
    bool bubblePointerEventPath(Widget* target, const PointerEvent& event);
    void clearPointerHoverSelfChilds();
    static void resetPointerInputForSystemTransition();
    bool containsPointerTarget(Widget* target) const;
    static void cancelPointerCapture();
    static void cancelPointerActivationCapture();
    static void cancelPointerCaptureForSubtree(const Widget* subtree);
    int checkChildState();
    void checkSelfState(EngineEvent& e);
    static void present();

public:
    bool checkPrevTimeElapsed(int64_t ms)
    {
        auto t = Engine::getTicks();
        if (t - prev_present_ticks_ >= ms)
        {
            prev_present_ticks_ = t;
            return true;
        }
        return false;
    }
};
