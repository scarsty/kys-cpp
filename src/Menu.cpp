#include "UiFlow.h"
#include "Menu.h"
#include "Button.h"
#include "ChessUiStyle.h"

bool Menu::onNavigate(UiNavigation navigation)
{
    const auto previous = focused_child_;
    navigateFocus(navigation);
    return focused_child_ != previous;
}

void Menu::arrange(int x, int y, int inc_x, int inc_y)
{
    for (const auto& c : childs_)
    {
        if (c->getVisible())
        {
            c->setPosition(x_ + x, y_ + y);
            x += inc_x;
            y += inc_y;
        }
    }
}

MenuList::MenuList(std::vector<std::string> items)
{
    setStrings(std::move(items));
}

void MenuList::setStrings(std::vector<std::string> strings, std::vector<Color> colors,
    std::vector<Color> outlineColors, std::vector<bool> animateOutlines,
    std::vector<int> outlineThicknesses)
{
    const int previous = focusedIndex();
    clearChilds();
    int len = 0;

    // In dark mode, add extra vertical spacing to prevent box overlap
    int item_spacing = font_size_ + 1;
    if (Engine::uiStyle() == 1)
    {
        item_spacing = font_size_ + 9;
    }

    for (int i = 0; i < strings.size(); ++i)
    {
        const auto& str = strings[i];
        if (str.length() > len)
        {
            len = str.length();
        }
        auto* b = addChild<Button>();
        b->setPosition(bounds().x + (0), bounds().y + (i * item_spacing));
        b->setText(str);
        b->setFontSize(font_size_);
        if (i < colors.size()) {
            b->setTextColor(colors[i]);
        }
        if (i < outlineColors.size() && (outlineColors[i].r || outlineColors[i].g || outlineColors[i].b || outlineColors[i].a)) {
            b->setCustomOutline(outlineColors[i]);
        }
        if (i < animateOutlines.size() && animateOutlines[i]) {
            b->setAnimateOutline(true);
        }
        if (i < outlineThicknesses.size() && outlineThicknesses[i] > 1) {
            b->setOutlineThickness(outlineThicknesses[i]);
        }
    }
    if (flat_size_) setFlatStyle(flat_size_->x, flat_size_->y);
    w_ = flat_size_ ? flat_size_->x : 10 * len;
    h_ = (flat_size_ ? flat_size_->y : item_spacing) * strings.size();
    focusChild(strings.empty() ? -1 : std::clamp(previous, 0, static_cast<int>(strings.size()) - 1));
}

void MenuList::setFlatStyle(int width, int rowHeight)
{
    flat_size_ = SDL_Point{width, rowHeight};
    setHaveBox(false);
    for (int i = 0; i < getChildCount(); ++i)
    {
        auto button = dynamic_cast<Button*>(childs_[i].get());
        assert(button);
        button->setFlatStyle(width, rowHeight - 4);
        button->setPosition(x_, y_ + i * rowHeight);
    }
    setSize(width, rowHeight * getChildCount());
}

void Menu::onPresentation()
{
    if (!focused_child_ || !focused_child_->getVisible() || !focused_child_->enabled())
    {
        focused_child_ = nullptr;
        navigateFocus({ UiNavigation::Next });
    }
}
