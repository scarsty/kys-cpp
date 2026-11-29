#pragma once
#include "UiTask.h"
#include <memory>
class RunNode;
class UiSession;
enum class UiPriority { Content, System };
enum class UiLayer { Screen, InputOnly, Decoration };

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
    UiLayer layer_;
    UiPriority priority_;
    class UiActionScope* actions_{};
};

class UiFlow
{
public:
    UiFlow(UiSession& session, UiPriority priority) : session_(session), priority_(priority) {}
    [[nodiscard]] UiTask<int> run(std::shared_ptr<RunNode> view, UiLayer layer = UiLayer::Screen);
    [[nodiscard]] UiTask<int> runAt(std::shared_ptr<RunNode> view, int x, int y);
    [[nodiscard]] UiPresentation show(std::shared_ptr<RunNode> view);
private:
    UiSession& session_;
    UiPriority priority_;
};
