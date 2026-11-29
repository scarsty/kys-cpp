#include "UiFlow.h"
#include "UiSession.h"
#include "RunNode.h"
#include "SubScene.h"
#include "Event.h"

bool UiPresentation::interactive() const
{
    return !advancing_ && actions_ && actions_->ready();
}

bool UiFlow::ownsInput() const
{
    auto* top = session_.owner();
    return session_.driver_.focused() && top && top->view_->flow_ == this;
}

UiPresentation::UiPresentation(UiSession& session, std::shared_ptr<RunNode> view, UiLayer layer, UiPriority priority)
    : session_(session), view_(std::move(view))
{
    if (session_.layers_.mount(*this, layer, priority)) session_.flushInput();
}

UiPresentation::~UiPresentation()
{
    if (session_.layers_.unmount(*this)) session_.flushInput();
}

UiPresentation UiFlow::show(std::shared_ptr<RunNode> view)
{
    return UiPresentation(session_, std::move(view), UiLayer::Decoration, priority_);
}

UiTask<int> UiFlow::runAt(std::shared_ptr<RunNode> view, int x, int y)
{
    view->setPosition(x, y);
    co_return co_await run(std::move(view));
}

UiTask<int> UiFlow::run(std::shared_ptr<RunNode> view, UiLayer layer)
{
    return runScreen(std::move(view), layer, nullptr);
}

UiTask<int> UiFlow::runScene(std::shared_ptr<Scene> scene)
{
    // Child screens share this scene's input scope until another scene or a system dialog takes focus.
    UiFlow sceneFlow(*this);
    auto eventUi = Event::getInstance()->useUi(sceneFlow);
    auto* controller = scene.get();
    co_return co_await sceneFlow.runScreen(std::move(scene), UiLayer::Screen, controller);
}

UiTask<int> UiFlow::runLocation(std::shared_ptr<SubScene> location)
{
    assert(game_);
    auto previous = std::exchange(game_->location, location.get());
    UiScopeExit restore([&] { game_->location = previous; });
    co_return co_await runScene(std::move(location));
}

UiTask<void> UiFlow::advanceScene(Scene& scene, UiPresentation& presentation)
{
    for (;;)
    {
        co_await presentation.sceneTick_.wait();
        if (session_.owner() != &presentation || !presentation.interactive() || scene.exit_) continue;
        presentation.advancing_ = true;
        UiScopeExit done([&] { presentation.advancing_ = false; });
        co_await scene.advance();
    }
}

UiTask<int> UiFlow::runScreen(std::shared_ptr<RunNode> view, UiLayer layer, Scene* scene)
{
    UiPresentation presentation(session_, view, layer, priority_);
    UiActionScope actions;
    assert(!view->scope_);
    view->scope_ = &actions;
    view->flow_ = this;
    view->exit_ = false;
    view->visible_ = true;
    UiScopeExit unmount([&] {
        presentation.actions_ = nullptr;
        view->scope_ = nullptr;
        view->running_ = false;
        view->onExit();
        view->flow_ = nullptr;
    });
    auto enter = [&]() -> UiTask<void> {
        co_await view->onEntrance();
        view->running_ = true;
        presentation.actions_ = &actions;
    };
    auto work = scene ? advanceScene(*scene, presentation) : UiTask<void>(boost::cobalt::noop{});
    co_await actions.run(enter(), session_.generation_, std::move(work));
    co_return view->result_;
}
