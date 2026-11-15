#pragma once

#include "Engine.h"
#include "UiActions.h"
#include "UiNavigation.h"
#include "UiTypes.h"
#include <memory>
#include <optional>
#include <utility>
#include <variant>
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
    friend class UiSession;
    friend class UiSdlDriver;
    friend class UiPresentation;
    friend class UiActionScope;
    friend class UiFlow;

public:
    using ShortcutKey = std::variant<KeyBoard, BP_GameControllerButton>;

    // 在建構控制項時註冊；分派輸入時注入所屬畫面的 UiFlow。
    // 動作可擷取畫面或值；可移除的控制項不得被動作跨暫停點借用。
    void onClick(Widget& target, UiAction action);
    void onHover(Widget& target, UiAction action, UiHoverOptions options = { });
    void onDismiss(UiAction action);
    void onContextMenu(UiAction action);
    // 明確將返回鍵與右鍵／選單鍵綁定為相同動作。
    void onBack(UiAction action);
    void onOpen(UiAction action);
    void onShortcut(ShortcutKey key, UiAction action);
    bool activate(const UiAction& action);
    bool actionRunning() const;

    enum class PointerResult
    {
        Ignored,
        Handled,
        Captured,    // 後續事件只交給此控制項；放開或取消時由框架結束擷取。
        Clicked,     // 已辨識完整點擊，由框架派送動作。
    };

    void dispatchInput(EngineEvent& event);
    void dispatchPointerEvent(PointerEvent event);
    void dispatchTextEvent(EngineEvent& event);

    bool textInputActive() const { return text_input_session_ != nullptr; }

    Widget* textInputTarget();

    Widget() = default;

    Widget(const Widget&) = delete;
    Widget& operator=(const Widget&) = delete;
    virtual ~Widget();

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

    bool inSideUi(UiPoint point) const
    {
        return visible_ && point.x > x_ && point.x < x_ + w_ && point.y > y_ && point.y < y_ + h_;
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

    struct FocusPosition
    {
        std::vector<int> children;
        bool keyboard{ };
    };
    FocusPosition focusPosition() const;
    void restoreFocusPosition(const FocusPosition& position);

    UiRect bounds() const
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

    State getState() const
    {
        return state_;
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

protected:
    // 點擊目標沿用框架的按壓辨識；手勢控制項自行辨識，確認不傳給祖先。
    enum class PointerBehavior
    {
        Passive,
        Click,
        Gesture
    };

    void setPointerBehavior(PointerBehavior behavior) { pointer_behavior_ = behavior; }

    virtual std::optional<UiRect> textInputArea() const { return { }; }

    virtual void onTextInputEnded() { }

    // 繪製前準備自身幾何與子控制項；框架接著準備子控制項。
    virtual void layout()
    {
    }

    // 僅由呈現堆疊呼叫根控制項；覆蓋畫面可保留場景，隱藏一般內容。
    virtual void drawBackground() { }

    // 只繪製自身，子控制項由框架依序繪製；尺寸應在繪製前確定。
    virtual void draw()
    {
    }

    // 僅對可見的呈現根控制項呼叫，在所有一般內容完成後補畫提示或淡入淡出。
    virtual void drawTopmostOverlay()
    {
    }

    // 僅供文字輸入控制項處理文字與 IME 按鍵，優先於子控制項的確認／取消。
    virtual bool onTextInputEvent(EngineEvent& e)
    {
        return false;
    }

    // 自訂導航未處理時，由框架繼續既有的焦點導航，不需呼叫基底實作。
    virtual bool onNavigate(UiNavigation navigation) { return false; }

    // 補充此控制項的手勢；Ignored 交回框架，不需呼叫基底實作。
    virtual PointerResult onPointerEvent(const PointerEvent& event);

    virtual void onTouchSample(const TouchSample& sample)
    {
    }

    virtual TouchPolicy touchPolicy() const
    {
        return TouchPolicy::PrimaryPointer;
    }

    bool isPressOK(EngineEvent& e);

    bool isPressCancel(EngineEvent& e);

    bool isPressContextMenu(EngineEvent& e);

    Widget* hoverTarget(UiPoint point);
    Widget* findPointerTarget(UiPoint point);

    bool visible_ = true;
    int x_ = 0;
    int y_ = 0;
    int w_ = 0;
    int h_ = 0;

    static void invalidatePointerOwnership();
    // 重用控制項但更換其內容時，立即結束舊的按壓與預覽。
    void invalidateInteractions();

private:
    std::vector<std::unique_ptr<Widget>> childs_;
    State state_ = NodeNormal;
    PointerBehavior pointer_behavior_ = PointerBehavior::Passive;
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
    std::vector<std::pair<ShortcutKey, UiAction>> shortcuts_;
    UiActionScope* action_scope_{ };
    bool action_hover_keyboard_{ };
    bool dispatchAction(const UiAction& action);
    bool confirmInput();
    void repeatNavigation();
    void updateActionHover(UiPoint point);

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

    void drawSelfChilds();
    void layoutSelfChilds();
    bool dispatchFocusedInput(EngineEvent& event, bool repeated = false);
    PointerResult handlePointerEvent(const PointerEvent& event);
    void routePointerEventToAncestors(
        Widget* target,
        const PointerEvent& event);
    void notifyPointerActivationPath(Widget* target);
    void clearPointerHoverSelfChilds();
    bool containsPointerTarget(const Widget* target) const;
    static bool cancelPointerCapture();
    static void cancelPointerCaptureForSubtree(const Widget* subtree);
    void checkSelfState(EngineEvent& e);
};
