#pragma once
#include "UiInput.h"
#include "UiLayers.h"
#include <memory>
class RunNode;
class UiSession;
class Scene;
class MainScene;
class SubScene;

// A presentation is attached for exactly the lifetime of its caller's scope.
class UiPresentation
{
public:
    UiPresentation(UiSession&, std::shared_ptr<RunNode>, UiLayer, UiPriority);
    ~UiPresentation();
    UiPresentation(const UiPresentation&) = delete;
    UiPresentation& operator=(const UiPresentation&) = delete;
private:
    friend class UiSession;
    friend class UiFlow;
    UiSession& session_;
    std::shared_ptr<RunNode> view_;
    class UiActionScope* actions_{};
    UiInput<bool> sceneTick_;
    bool advancing_{};
    bool interactive() const;
};

class UiFlow
{
public:
    struct GameContext
    {
        MainScene& world;
        SubScene* location{};
    };
    UiFlow(UiSession& session, UiPriority priority) : session_(session), priority_(priority) {}
    UiFlow(UiSession& session, GameContext& game) : session_(session), priority_(UiPriority::Content), game_(&game) {}
    GameContext* game() const { return game_; }
    bool ownsInput(const RunNode& view) const;
    [[nodiscard]] UiTask<int> run(std::shared_ptr<RunNode> view, UiLayer layer = UiLayer::Screen);
    [[nodiscard]] UiTask<int> runScene(std::shared_ptr<Scene> scene);
    [[nodiscard]] UiTask<int> runLocation(std::shared_ptr<SubScene> location);
    [[nodiscard]] UiTask<int> runAt(std::shared_ptr<RunNode> view, int x, int y);
    [[nodiscard]] UiPresentation show(std::shared_ptr<RunNode> view);
private:
    UiTask<int> runScreen(std::shared_ptr<RunNode> view, UiLayer layer, Scene* scene);
    UiTask<void> advanceScene(Scene& scene, UiPresentation& presentation);
    UiSession& session_;
    UiPriority priority_;
    GameContext* game_{};
};
