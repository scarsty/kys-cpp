#include "Talk.h"
#include "DisplayText.h"
#include "Engine.h"
#include "Font.h"
#include "TextureManager.h"
#include "UIRenderer.h"
#include "UiFlow.h"
#include <string>

void Talk::draw()
{
    if (!content_.empty())
    {
        x_ = 250;
        int x_text = x_ + 25;
        if (head_id_ >= 0)
        {
            UIRenderer::getInstance()->drawTexture("head", head_id_, x_ - 200, y_ + 50);
        }
        UIRenderer::getInstance()->fillColor({ 0, 0, 0, 160 }, x_, y_ + 65, 530, 150);
        int end_line = current_line_ + height_;
        if (end_line > content_lines_.size()) { end_line = static_cast<int>(content_lines_.size()); }
        for (int i = current_line_; i < end_line; i++)
        {
            Font::getInstance()->draw(content_lines_[i], 24, x_text, y_ + 75 + 34 * (i - current_line_), { 255, 255, 255, 255 });
        }
    }
}

UiTask<void> Talk::advancePage()
{
    Engine::getInstance()->setInterValControllerPress(200);
    if (current_line_ + height_ >= content_lines_.size())
    {
        co_await complete(0);
    }
    else
    {
        current_line_ += height_;
    }
}

void Talk::prepareText()
{
    current_line_ = 0;
    content_lines_ = KysChess::wrapDisplayText(content_, 40, true, KysChess::DisplayTextWrapping::Prose);
}
