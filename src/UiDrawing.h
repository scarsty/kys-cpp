#pragma once

#include "UIRenderer.h"
#include "Widget.h"

// 固定內容沿用一般子項的繪製順序，不參與輸入或焦點。
class UiDrawing : public Widget
{
public:
    UiDrawing() { setEnabled(false); }

    UIRenderer::Drawing content;

    void draw() override { UIRenderer::getInstance()->draw(content); }
};
