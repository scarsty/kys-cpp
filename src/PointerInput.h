#ifndef KYS_SRC_POINTER_INPUT_H
#define KYS_SRC_POINTER_INPUT_H

#include "SDL3/SDL.h"
#include "UiTypes.h"

#include <compare>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <set>
#include <vector>

struct WindowPoint
{
    float x{ };
    float y{ };
};

enum class PointerPhase
{
    Motion,
    ButtonDown,
    ButtonUp,
    Cancel,
    Wheel
};
enum class PointerSource
{
    Mouse,
    Touch
};
enum class TouchPhase
{
    Down,
    Motion,
    Up,
    Canceled
};
enum class TouchCancelScope
{
    Contact,
    All
};
enum class TouchPolicy
{
    PrimaryPointer,
    DirectTouch
};

constexpr bool pointerCaptureInvalidationNeeded(bool captureActive, bool capturedInSubtree)
{
    return captureActive && capturedInSubtree;
}

constexpr bool pointerCaptureContactRejectionNeeded(PointerSource source)
{
    return source == PointerSource::Touch;
}

struct TouchFingerKey
{
    SDL_TouchID touchId{ };
    SDL_FingerID fingerId{ };
    auto operator<=>(const TouchFingerKey&) const = default;
};

struct PointerIdentity
{
    PointerSource source{ };
    std::uint64_t pointerId{ };
    std::uint8_t button{ };
    auto operator<=>(const PointerIdentity&) const = default;
};

struct PointerEvent
{
    uint8_t clicks{ };
    PointerPhase phase{ };
    PointerSource source{ };
    std::uint64_t pointerId{ };
    std::uint8_t button{ };
    bool buttonDown{ };
    WindowPoint windowPosition{ };
    WindowPoint windowDelta{ };
    UiPoint uiPosition{ };
    UiPoint uiDelta{ };
    bool insidePresent{ };
    UiPoint wheel{ };
    std::uint64_t timestamp{ };
    SDL_WindowID windowId{ };
};

struct PresentLayoutInput
{
    int windowWidth{ };
    int windowHeight{ };
    int textureWidth{ };
    int textureHeight{ };
    int uiWidth{ };
    int uiHeight{ };
    bool keepRatio = true;
    double rotation{ };
    double ratioX = 1.0;
    double ratioY = 1.0;
    auto operator<=>(const PresentLayoutInput&) const = default;
};

struct PresentGeometrySnapshot
{
    std::uint64_t revision{ };
    int windowWidth{ };
    int windowHeight{ };
    SDL_Rect presentRect{ };
    int uiWidth{ };
    int uiHeight{ };

    UiPoint toUiPosition(WindowPoint point) const;
    UiPoint toUiDelta(WindowPoint delta) const;
    bool insidePresent(WindowPoint point) const;
    SDL_Rect toWindowRect(UiRect frame) const;
};

struct TouchSample
{
    TouchPhase phase{ };
    TouchFingerKey key{ };
    WindowPoint windowPosition{ };
    WindowPoint windowDelta{ };
    UiPoint uiPosition{ };
    UiPoint uiDelta{ };
    bool insidePresent{ };
    float pressure{ };
    TouchCancelScope cancelScope = TouchCancelScope::Contact;
    SDL_WindowID windowId{ };
    std::uint64_t timestamp{ };
};

PresentGeometrySnapshot computePresentLayout(const PresentLayoutInput& input, std::uint64_t revision);
bool applyWindowResizeToPresentLayout(PresentLayoutInput& input, const SDL_Event& event);
TouchSample makeTouchSample(
    TouchPhase phase,
    TouchFingerKey key,
    float normalizedX,
    float normalizedY,
    float normalizedDx,
    float normalizedDy,
    float pressure,
    SDL_WindowID windowId,
    std::uint64_t timestamp,
    const PresentGeometrySnapshot& geometry);
bool isResidualSyntheticPointerEvent(const SDL_Event& event);

class QueuedSdlEvent
{
public:
    explicit QueuedSdlEvent(const SDL_Event& event);
    QueuedSdlEvent(QueuedSdlEvent&&) noexcept = default;
    QueuedSdlEvent& operator=(QueuedSdlEvent&&) noexcept = default;
    QueuedSdlEvent(const QueuedSdlEvent&) = delete;
    QueuedSdlEvent& operator=(const QueuedSdlEvent&) = delete;

    const SDL_Event& event() const { return event_; }

private:
    const char* copyString(const char* source);
    const char** copyStringList(const char* const* source, int count);

    SDL_Event event_{ };
    std::vector<std::unique_ptr<char[]>> strings_;
    std::unique_ptr<const char*[]> stringList_;
};

class PrimaryPointerTracker
{
public:
    bool onDown(TouchFingerKey key);
    void onTerminal(TouchFingerKey key);
    bool isPrimary(TouchFingerKey key) const;

    bool hasPrimary() const { return hasPrimary_; }

    void reset();

private:
    std::set<TouchFingerKey> contacts_;
    TouchFingerKey primary_{ };
    bool hasPrimary_{ };
};

struct FingerEventDispatch
{
    TouchSample sample{ };
    bool primary{ };
    bool primaryGameEligible{ };
    bool physicalSequenceEnded{ };
};

class PointerInput
{
public:
    static PointerInput& instance();

    bool initializeActions();
    bool enqueueApplicationContextMenuAction() const;
    bool isApplicationContextMenuEvent(const SDL_Event& event) const;

    void commitPresentGeometry(PresentGeometrySnapshot geometry) { geometry_ = geometry; }

    void discardPendingUserInput();

    void enqueue(QueuedSdlEvent event) { pending_.push_back(std::move(event)); }

    std::size_t pendingCount() const { return pending_.size(); }

    bool empty() const { return pending_.empty(); }

    bool frontIsPointer() const;
    QueuedSdlEvent popPending();

    const PresentGeometrySnapshot& presentGeometry() const { return geometry_; }

    PointerEvent makeMousePointerEvent(const SDL_Event& event);
    PointerEvent makeTouchPointerEvent(const TouchSample& sample) const;
    std::optional<FingerEventDispatch> processFingerEvent(const SDL_Event& event);

    UiPoint logicalPointerUiPosition() const { return logicalPointerUiPosition_; }
    bool hasMouseHover() const { return mouseHover_; }
    void clearMouseHover() { mouseHover_ = false; }

    void resetTouchState();
    void rejectActiveTouchContacts();

    static bool isPointerEventType(std::uint32_t type);

private:
    std::deque<QueuedSdlEvent> pending_;
    PresentGeometrySnapshot geometry_{ };
    PrimaryPointerTracker primaryTracker_;
    std::set<TouchFingerKey> physicalContacts_;
    std::set<TouchFingerKey> rejectedPhysicalContacts_;
    WindowPoint mouseWindowPosition_{ };
    UiPoint logicalPointerUiPosition_{ };
    bool primaryGameSequenceActive_{ };
    bool mouseHover_{};
    std::uint32_t applicationContextMenuEventType_{ };
};

#endif // KYS_SRC_POINTER_INPUT_H
