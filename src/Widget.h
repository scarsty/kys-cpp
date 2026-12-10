#ifndef KYS_SRC_WIDGET_H
#define KYS_SRC_WIDGET_H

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

// Visual widget: manages drawing, containment, and synchronous input without launching UI flows.
class Widget
{
    friend class UiSession;
    friend class UiSdlDriver;
    friend class UiPresentation;
    friend class UiActionScope;
    friend class UiFlow;

public:
    using ShortcutKey = std::variant<KeyBoard, BP_GameControllerButton>;

    // Registered during widget construction; the owning screen's UiFlow is injected on input dispatch.
    // Actions may capture screens or values; removable widgets must not be borrowed across suspension points.
    void onClick(UiAction action);
    void onHover(UiAction action, UiHoverOptions options = { });
    void onDismiss(UiAction action);
    void onContextMenu(UiAction action);
    // Explicitly binds both back and right-click/context-menu to the same action.
    void onBack(UiAction action);
    void onOpen(UiAction action);
    void onShortcut(ShortcutKey key, UiAction action);
    bool activate(const UiAction& action);
    bool actionRunning() const;

    enum class PointerResult
    {
        Ignored,
        Handled,
        Captured,    // Route subsequent events exclusively to this widget until release or cancel ends capture.
        Clicked,     // Complete click recognized; the framework dispatches the action.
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
    void moveChildTo(int from, int to);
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

    // Widget state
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
    bool usesKeyboardFocus() const { return action_hover_keyboard_; }
    void setKeyboardFocusMode(bool keyboard) { action_hover_keyboard_ = keyboard; }

    // Click targets reuse framework press recognition; gesture widgets recognize gestures themselves without bubbling confirmation to ancestors.
    enum class PointerBehavior
    {
        Passive,
        Click,
        Gesture
    };

    void setPointerBehavior(PointerBehavior behavior) { pointer_behavior_ = behavior; }

    virtual std::optional<UiRect> textInputArea() const { return { }; }

    virtual void onTextInputEnded() { }

    // Prepares own geometry and children before drawing; the framework then prepares child widgets.
    virtual void layout()
    {
    }

    // Called only on root widgets by the presentation stack; overlays may keep the scene visible while hiding regular content.
    virtual void drawBackground() { }

    // Draws only itself while the framework draws children in order; bounds should be finalized before drawing.
    virtual void draw()
    {
    }

    // Called only on visible presentation roots after regular content to draw tooltips or fades on top.
    virtual void drawTopmostOverlay()
    {
    }

    // For text-input widgets to handle text and IME keys before child confirm/cancel handling.
    virtual bool onTextInputEvent(EngineEvent& e)
    {
        return false;
    }

    // If custom navigation does not handle the event, the framework continues default focus navigation; no need to call base.
    virtual bool onNavigate(UiNavigation navigation) { return false; }

    // Adds custom gestures for this widget; returning Ignored hands back to the framework without calling base.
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
    // Immediately ends active presses and hover previews when reusing a widget for different content.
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

#endif // KYS_SRC_WIDGET_H
