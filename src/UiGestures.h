#ifndef KYS_SRC_UI_GESTURES_H
#define KYS_SRC_UI_GESTURES_H

#include "PointerInput.h"
#include <cstdint>
#include <string>
#include <utility>

// Combines SDL mouse click counts with stable widget identity; touch reuses the same 500ms tap interval.
// Consumes the rest of the same multi-click burst after dispatch to avoid hitting an adjacent tile or recalling a newly placed piece.
struct UiClickSequence
{
    std::string key;
    uint64_t lastTimestamp{};
    bool consumed{};

    bool release(const std::string &target, uint8_t clicks, uint64_t timestamp, bool touch, bool singleClick = false)
    {
        const bool close = timestamp >= lastTimestamp && timestamp - lastTimestamp <= 500000000;
        if (consumed && close)
        {
            lastTimestamp = timestamp;
            return false;
        }
        const bool doubleClick = key == target && close && (touch || clicks == 2);
        key = target;
        lastTimestamp = timestamp;
        consumed = singleClick || doubleClick;
        return consumed;
    }

    void reset()
    {
        *this = {};
    }
};

// Long press only opens details; releasing or leaving cancels button activation even if the pointer moves back.
struct UiLongPress
{
    std::string key;
    double startedAt{};
    bool canceled{};

    void start(std::string target, double now)
    {
        key = std::move(target);
        startedAt = now;
        canceled = false;
    }

    void move(const std::string &target)
    {
        if (target != key)
        {
            canceled = true;
        }
    }

    bool visible(double now) const
    {
        return !key.empty() && !canceled && now - startedAt >= 350;
    }

    bool release(double now)
    {
        const bool consumed = !key.empty() && (canceled || visible(now));
        reset();
        return consumed;
    }

    void reset()
    {
        *this = {};
    }
};

struct UiPressTarget
{
    std::string key;
    std::string shortcutIdentity;
    bool singleClickShortcut{};
    bool longPressPreview{};
};

struct UiPressResult
{
    enum Action
    {
        None,
        Pressed,
        Click,
        Shortcut,
        PreviewReleased,
        Canceled
    };
    Action action{};
    std::string key;
    bool touch{};
};

// Recognizes complete gestures against a stable target; leaving, long-pressing, or multi-clicking suppresses normal click commit.
class UiPressGesture
{
  public:
    UiPressResult process(const PointerEvent &event, const UiPressTarget &target, double now,
                          bool touchEmulation = false)
    {
        const bool touch = event.source == PointerSource::Touch || touchEmulation;
        if (event.phase == PointerPhase::Cancel)
        {
            reset();
            return {UiPressResult::Canceled};
        }
        if (event.phase == PointerPhase::Motion)
        {
            preview_.move(target.key);
            return {};
        }
        if (event.button != SDL_BUTTON_LEFT)
            return {};
        if (event.phase == PointerPhase::ButtonDown)
        {
            pressed_ = target.key;
            preview_.reset();
            if (touch && target.longPressPreview)
                preview_.start(target.key, now);
            return {UiPressResult::Pressed, pressed_, touch};
        }
        if (event.phase != PointerPhase::ButtonUp)
            return {};
        const auto pressed = std::exchange(pressed_, {});
        if (preview_.release(now))
        {
            clicks_.reset();
            return {UiPressResult::PreviewReleased, pressed, touch};
        }
        if (pressed.empty() || pressed != target.key)
        {
            clicks_.reset();
            return {};
        }
        if (!target.shortcutIdentity.empty())
        {
            if (clicks_.release(target.shortcutIdentity, event.clicks, event.timestamp, touch,
                                target.singleClickShortcut))
                return {UiPressResult::Shortcut, pressed, touch};
        }
        else
            clicks_.reset();
        return {UiPressResult::Click, pressed, touch};
    }

    const std::string &pressed() const
    {
        return pressed_;
    }
    const std::string &previewTarget() const
    {
        return preview_.key;
    }
    bool previewVisible(double now) const
    {
        return preview_.visible(now);
    }

    bool canPreview() const
    {
        return !preview_.key.empty() && !preview_.canceled;
    }
    void cancelPress()
    {
        pressed_.clear();
        preview_.reset();
    }
    void reset()
    {
        cancelPress();
        clicks_.reset();
    }

  private:
    std::string pressed_;
    UiClickSequence clicks_;
    UiLongPress preview_;
};

#endif // KYS_SRC_UI_GESTURES_H
