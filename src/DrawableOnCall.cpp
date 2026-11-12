#include "DrawableOnCall.h"

DrawableOnCall::DrawableOnCall(std::function<void()> draw) : draw_(std::move(draw))
{
}

void DrawableOnCall::draw()
{
    draw_();
}
