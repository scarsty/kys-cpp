#pragma once
#include "UiLoop.h"
#include "UiSdlDriver.h"
#include <memory>
#include <vector>

class RunNode;
enum class UiPriority { Content, System };

class UiSession
{
public:
    UiSession();
    ~UiSession();
    static UiSession& current();
    void start(UiTask<void> application);
    bool iterate() { return loop_.iterate(); }
    void enqueue(const SDL_Event& event) { driver_.enqueue(event); }
    void requestShutdown();
    void requestClose();
    void flushInput();
    UiTask<int> runView(std::shared_ptr<RunNode> view, bool draw, UiPriority priority = UiPriority::Content);
    UiTask<void> runGame(UiTask<int> game);
    void returnToTitle();
    bool inGame() const { return leaveGame_.waiting(); }
    std::uint64_t inputGeneration() const { return generation_; }

    auto overlay(const std::function<void(void*)>& draw, void* data)
    {
        auto previous = std::move(overlay_);
        overlay_ = [draw, data] { if (draw) draw(data); };
        return UiScopeExit([this, previous = std::move(previous)] { overlay_ = previous; });
    }

private:
    friend class UiSdlDriver;
    struct Presentation
    {
        RunNode& view;
        UiPriority priority;
        UiInput<bool> wake;
        std::deque<UiEvent> events;
        bool interactive{};
    };
    std::vector<Presentation*> presentations_;
    RunNode* focusedView_{};
    Presentation* owner() const;
    void offer(UiEvent input);
    void render();
    UiTask<void> supervise(UiTask<void> application);
    UiTask<void> systemDialogs();
    UiTask<void> serveInput();
    UiSdlDriver driver_;
    UiLoop loop_;
    UiInput<bool> shutdown_, close_, leaveGame_;
    std::function<void()> overlay_;
    std::uint64_t generation_{};
    static UiSession* active_;
};
