#pragma once

#include "PointerInput.h"
#include <deque>
#include <set>
#include <string>

class Widget;
class UiSession;

enum class UiInputGate
{
    Ready,
    NoPresentation,
    WindowInactive,
    Covered,
    AwaitingPresentation,
    NoActionScope,
    Busy,
    BeforeCutoff,
    RejectedHold
};

enum class UiDecision
{
    OwnerChanged,
    InputRejected,
    ActionRejected,
    ActionAccepted,
    DisabledControl,
    CaptureCancelled,
    CaptureRemoved,
    CaptureHidden,
    CaptureDisabled,
    CaptureLayoutChanged,
    CaptureTransition,
    CaptureInvalid
};

// 診斷資料只有值；樹路徑每次重新解析，不借用或持有控制項。
class UiDiagnostics
{
public:
    explicit UiDiagnostics(UiSession& session) : session_(session) { }

    ~UiDiagnostics();
    void setEnabled(bool enabled);

    bool enabled() const { return enabled_; }

    bool handleKey(const SDL_Event& event);

    struct Presentation
    {
        std::string path;
        bool system{ }, modal{ }, presented{ }, actionWaiting{ }, busy{ };
        UiInputGate gate{ };
        std::uint64_t hover{ };
    };

    struct Control
    {
        std::string path, type, actions;
        SDL_Rect bounds{ };
        bool visible{ }, enabled{ }, ancestorsAvailable{ }, focused{ }, captured{ }, hit{ };
    };

    struct Snapshot
    {
        std::vector<Presentation> presentations;
        std::vector<Control> controls;
        std::string owner, focus, capture, hit;
        UiInputGate gate{ };
        std::optional<PointerIdentity> pointer;
    };

    struct Entry
    {
        UiDecision decision{ };
        UiInputGate gate{ };
        std::string target;
    };

    Snapshot snapshot();

    const std::deque<Entry>& trace() const { return trace_; }

    const std::string& selectedPath() const { return selected_; }

    void select(std::string path) { selected_ = std::move(path); }

    void moveSelection(int step);
    void ownerChanged();
    void draw();
    static void record(UiDecision decision, const Widget* target = nullptr, UiInputGate gate = UiInputGate::Ready);
    static const char* gateName(UiInputGate gate);
    static const char* decisionName(UiDecision decision);

private:
    UiSession& session_;
    bool enabled_{ };
    bool showBounds_ = true;
    std::string selected_, previousOwner_;
    std::deque<Entry> trace_;
    std::set<SDL_Keycode> consumedKeys_;
    static inline UiDiagnostics* active_{ };
    std::string path(const Widget* widget) const;
};
