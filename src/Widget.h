#pragma once
#include "Engine.h"
#include "UiActions.h"
#include "UiNavigation.h"
#include "UiDiagnostics.h"
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

class UiActionScope;
class UiSession;

enum class UiBackground
{
    None,
    PreviousScreen,
    SceneOnly
};

enum class UiFocusDirection
{
    Vertical,
    Horizontal,
    Spatial
};

// 視覺控制項：只管理繪製、包含關係與同步輸入，不啟動介面流程。
class Widget
{
    friend class UiDiagnostics;
    friend class UiSession;
    friend class UiPresentation;
    friend class UiActionScope;
    friend class UiFlow;

public:
    // 在建構控制項時註冊；分派輸入時注入所屬畫面的 UiFlow。
    // 動作可擷取畫面或值；可移除的控制項不得被動作跨暫停點借用。
    void onClick(Widget& target, UiAction action);
    void onHover(Widget& target, UiAction action);
    void onDismiss(UiAction action);
    void onContextMenu(UiAction action);
    // 明確將返回鍵與右鍵／選單鍵綁定為相同動作。
    void onBack(UiAction action);
    void onOpen(UiAction action);
    void onShortcut(Keycode key, UiAction action);
    bool activate(const UiAction& action);
    bool actionRunning() const;

    virtual void onValueChanged() { }

    enum class PointerResult
    {
        Ignored,
        Handled,
        Captured,
        Released,
    };

    void dispatchInput(EngineEvent& event);
    void dispatchPointerEvent(PointerEvent event);
    void dispatchTextEvent(EngineEvent& event);

    virtual std::optional<SDL_Rect> textInputArea() const
    {
        return { };
    }

    virtual void onTextInputEnded() { }
    bool textInputActive() const { return text_input_session_ != nullptr; }

    Widget* textInputTarget();

    Widget()
    {
    }

    Widget(const Widget&) = delete;
    Widget& operator=(const Widget&) = delete;
    virtual ~Widget();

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

    Widget& addChild(std::unique_ptr<Widget> element);
    Widget& addChild(std::unique_ptr<Widget> element, int x, int y);

    template <class T, class... Args>
    T* addChild(Args&&... args)
    {
        auto child = std::make_unique<T>(std::forward<Args>(args)...);
        auto* result = child.get();
        addChild(std::move(child));
        return result;
    }

    Widget* getChild(int i)
    {
        return childs_[i].get();
    }

    const std::vector<std::unique_ptr<Widget>>& getChilds() const
    {
        return childs_;
    }

    int getChildCount() const
    {
        return static_cast<int>(childs_.size());
    }

    void removeChild(Widget& element);
    void clearChilds();

    Widget* parent() const
    {
        return parent_;
    }

    auto& setPosition(this auto& self, int x, int y)
    {
        static_cast<Widget&>(self).setPositionImpl(x, y);
        return self;
    }

    auto& setSize(this auto& self, int w, int h)
    {
        auto& widget = static_cast<Widget&>(self);
        widget.w_ = w;
        widget.h_ = h;
        return self;
    }

    bool inSideUi(float x, float y) const
    {
        return visible_ && x > x_ && x < x_ + w_ && y > y_ && y < y_ + h_;
    }

    bool getVisible() const
    {
        return visible_;
    }

    auto& setVisible(this auto& self, bool visible)
    {
        static_cast<Widget&>(self).setVisibleImpl(visible);
        return self;
    }

    auto& setEnabled(this auto& self, bool enabled)
    {
        static_cast<Widget&>(self).setEnabledImpl(enabled);
        return self;
    }

    bool enabled() const
    {
        return enabled_;
    }

    bool hasKeyboardFocus() const;
    void focus();

    SDL_Rect bounds() const
    {
        return { x_, y_, w_, h_ };
    }

    auto& setDimBackground(this auto& self, bool dim)
    {
        static_cast<Widget&>(self).dim_background_ = dim;
        return self;
    }

    auto& setBackgroundPolicy(this auto& self, UiBackground background)
    {
        static_cast<Widget&>(self).background_ = background;
        return self;
    }

    UiBackground backgroundPolicy() const { return background_; }

    auto& setNavigationKeys(this auto& self, UiNavigationKeys keys)
    {
        static_cast<Widget&>(self).navigation_keys_ = keys;
        return self;
    }

    auto& setFocusNavigation(this auto& self, UiFocusDirection direction)
    {
        auto& widget = static_cast<Widget&>(self);
        widget.focus_direction_ = direction;
        widget.setNavigationKeys(UiNavigationKeys::ArrowsAndWasd);
        return self;
    }

    //状态
    enum State
    {
        NodeNormal,
        NodePass,
        NodePress,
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

    bool isInputOwner() const
    {
        return input_root_ == this;
    }

    int focusedIndex() const
    {
        for (int i = 0; i < childs_.size(); ++i)
        {
            if (childs_[i].get() == focused_child_)
            {
                return i;
            }
        }
        return -1;
    }

    Widget* focusedChild() const { return focused_child_; }

    bool navigateFocus(UiNavigation navigation);

    void focusChild(int index)
    {
        focused_child_ = index >= 0 && index < childs_.size() ? childs_[index].get() : nullptr;
    }

    virtual void layout()
    {
    }

    virtual void drawBackground() { }

    virtual void draw()
    {
    }    //如何画本节点

    // 可在所有圖層繪製完成後補畫的最上層內容，例如場景 HUD 提示。
    virtual void drawTopmostOverlay()
    {
    }

    // 同步辨識焦點路徑上的低階輸入；畫面操作由註冊的協程接續執行。
    virtual bool onEvent(EngineEvent& e)
    {
        return false;
    }

    virtual bool onNavigate(UiNavigation navigation);

    virtual PointerResult onPointerEvent(const PointerEvent& event);

    virtual void onTouchSample(const TouchSample& sample)
    {
    }

    virtual void onPointerInputReset()
    {
        state_ = NodeNormal;
    }

    virtual TouchPolicy touchPolicy() const
    {
        return TouchPolicy::PrimaryPointer;
    }

    virtual uint64_t controlLayoutRevision() const
    {
        return 0;
    }

    bool isPressOK(EngineEvent& e);

    bool isPressCancel(EngineEvent& e);

    bool isPressContextMenu(EngineEvent& e);

protected:
    void notifyValueChanged();

    Widget* hoverTarget(SDL_FPoint point);
    Widget* findPointerTarget(SDL_FPoint point);

    std::vector<std::unique_ptr<Widget>> childs_;
    bool visible_ = true;
    int x_ = 0;
    int y_ = 0;
    int w_ = 0;
    int h_ = 0;

    static int render_message_;

    static void invalidatePointerOwnership();

private:
    void setPositionImpl(int x, int y);
    void setVisibleImpl(bool visible);
    void setEnabledImpl(bool enabled);

    Widget* focused_child_{ };
    UiSession* text_input_session_{ };
    UiBackground background_ = UiBackground::PreviousScreen;
    UiNavigationKeys navigation_keys_ = UiNavigationKeys::Arrows;
    std::optional<UiFocusDirection> focus_direction_;
    bool dim_background_ = false;
    UiAction click_action_;
    UiHoverAction hover_action_;
    bool enabled_ = true;
    UiAction dismiss_action_;
    UiAction context_action_;
    UiAction open_action_;
    std::vector<std::pair<Keycode, UiAction>> shortcuts_;
    UiActionScope* action_scope_{ };
    bool action_hover_keyboard_{ };
    bool dispatchAction(const UiAction& action);
    bool confirmInput();
    void repeatNavigation();
    void updateActionHover(SDL_FPoint point);

    static double global_prev_present_ticks_;
    static double refresh_interval_;
    struct InputDispatch
    {
        InputDispatch* previous = input_dispatch_;

        InputDispatch()
        {
            input_dispatch_ = this;
        }

        ~InputDispatch()
        {
            input_dispatch_ = previous;
        }
    };

    static inline InputDispatch* input_dispatch_{ };

    UiNavigationRepeat navigation_repeat_;
    static inline Widget* input_root_{ };
    static Widget* pointer_capture_;
    static PointerIdentity pointer_capture_identity_;
    Widget* parent_{ };
    void resetPointerState();

    struct RoutedPointerEvent
    {
        Widget* target{ };
        PointerResult result{ };
    };

    void drawSelfChilds();
    void layoutSelfChilds();
    bool dispatchFocusedInput(EngineEvent& event, bool repeated = false);
    std::optional<RoutedPointerEvent> routePointerEventToAncestors(
        Widget* target,
        const PointerEvent& event);
    void notifyPointerActivationPath(Widget* target);
    void bubblePointerEventPath(Widget* target, const PointerEvent& event);
    void clearPointerHoverSelfChilds();
    static void resetPointerInputForSystemTransition();
    bool containsPointerTarget(const Widget* target) const;
    static void cancelPointerCapture(UiDecision reason = UiDecision::CaptureCancelled);
    static void cancelPointerCaptureForSubtree(const Widget* subtree, UiDecision reason = UiDecision::CaptureRemoved);
    void checkSelfState(EngineEvent& e);
    static void present();
};
