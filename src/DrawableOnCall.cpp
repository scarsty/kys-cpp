#include "DrawableOnCall.h"

DrawableOnCall::DrawableOnCall(std::function<void(DrawableOnCall*)> draw, std::function<void(DrawableOnCall*, EngineEvent&)> deal_event) :
    draw_(std::move(draw)), deal_event_(std::move(deal_event))
{
}

void DrawableOnCall::updateScreenWithID(int id)
{
    id_ = id;
}

int DrawableOnCall::getID()
{
    return id_;
}

void DrawableOnCall::draw()
{
    draw_(this);
}

UiTask<void> DrawableOnCall::dealEvent(EngineEvent& e)
{
    if (deal_event_)
    {
        deal_event_(this, e);
    }
    return boost::cobalt::noop{};
}
