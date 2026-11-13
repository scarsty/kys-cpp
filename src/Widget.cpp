#include "Widget.h"
#include "Font.h"
#include "UIRenderer.h"
#include <format>

void Widget::present()
{
    auto t = Engine::getTicks() - global_prev_present_ticks_;
    auto e = Engine::getInstance();
    if (render_message_)
    {
        int w = e->getUIWidth();
        int h = e->getUIHeight();
        Font::getInstance()->draw(std::format("Render one frame in {:.3f} ms", t), 20, w - 300, h - 60);
        Font::getInstance()->draw(std::format("Render texture time is {}", Engine::getInstance()->getRenderTimes()), 20, w - 300, h - 35);
        e->resetRenderTimes();
    }
    e->renderMainTextureToWindow();
    UIRenderer::getInstance()->execute();
    e->renderPresent();
    e->setRenderMainTexture();

    global_prev_present_ticks_ = Engine::getTicks();
}
