#pragma once

#include "PointerInput.h"
#include <cstdint>
#include <string>
#include <utility>

// 第一次點選鎖定操作，第二次才執行；不設時限，讓玩家能讀完資訊。
// 切換操作、取消或重新開啟畫面時解除鎖定。
struct UiConfirmation
{
    std::string armedKey;

    bool confirm(const std::string& key)
    {
        if (armedKey == key)
        {
            reset();
            return true;
        }
        armedKey = key;
        return false;
    }

    void reset() { armedKey.clear(); }

    void cancelUnless(const std::string& key)
    {
        if (armedKey != key)
        {
            reset();
        }
    }
};

// SDL 的滑鼠雙擊計數搭配穩定控制項身分；觸控沿用相同的 500ms 點擊間隔。
// 成功派送後吞掉同一串連點，避免移位後誤操作鄰格或把剛上陣的棋子撤回。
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

// 長按只顯示說明；放開或移出後不執行按鈕，即使移回原位置也不執行。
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

// 以穩定目標辨識完整手勢；移出、長按及連點不會再次提交普通點擊。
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
