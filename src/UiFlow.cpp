#include "UiFlow.h"
#include "UiSession.h"
#include "RunNode.h"

UiPresentation::UiPresentation(UiSession& session, std::shared_ptr<RunNode> view, UiLayer layer, UiPriority priority)
    : session_(session), view_(std::move(view)), layer_(layer), priority_(priority)
{
    auto* previous = session_.owner();
    session_.presentations_.push_back(this);
    if (previous != session_.owner()) session_.flushInput();
}

UiPresentation::~UiPresentation()
{
    const bool owned = session_.owner() == this;
    std::erase(session_.presentations_, this);
    if (owned) session_.flushInput();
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
    co_await actions.run(enter(), session_.generation_);
    co_return view->result_;
}
