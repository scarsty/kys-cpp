#include "Menu.h"
#include "Button.h"

MenuText::MenuText(std::vector<std::string> items, int fontSize)
{
    setBackgroundPolicy(UiBackground::PreviousScreen);
    setFocusNavigation(UiFocusDirection::Spatial);
    onBack(resultAction(-1));
    for (int index = 0; index < items.size(); ++index)
    {
        auto* button = addChild<Button>();
        button->setFontSize(fontSize).setText(std::move(items[index]));
        onClick(*button, resultAction(index));
    }
    arrange(0, 0, 0, fontSize + 9);
}

void MenuText::arrange(int x, int y, int incrementX, int incrementY)
{
    for (const auto& child : getChilds())
    {
        if (child->getVisible())
        {
            child->setPosition(x_ + x, y_ + y);
            x += incrementX;
            y += incrementY;
        }
    }
}
