#include "UiFlow.h"
#include "Menu.h"
#include "Button.h"
#include "ChessUiStyle.h"

Menu::Menu()
{
    active_child_ = 0;
}

Menu::~Menu()
{
}

bool Menu::onNavigate(UiNavigation navigation)
{
    if (navigation.action == UiNavigation::PageUp || navigation.action == UiNavigation::PageDown)
    {
        if (!ud_style_)
            return false;
        navigation.action = navigation.step() < 0 ? UiNavigation::Up : UiNavigation::Down;
    }
    else if (navigation.action != UiNavigation::Next && navigation.action != UiNavigation::Previous)
    {
        if (ud_style_ || (!navigation.dx() && (lr_style_ || !navigation.dy())))
        {
            return false;
        }
    }
    const auto previous = active_child_;
    navigateFocus(navigation);
    forceActiveChild();
    return active_child_ != previous;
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

bool Menu::onConfirm()
{
    checkActiveToResult();
    start_ = active_child_;
    return result_ >= 0 && completeFromInput(result_);
}

bool Menu::onCancel()
{
    result_ = -1;
    return completeFromInput(result_);
}

MenuText::MenuText(std::vector<std::string> items) :
    MenuText()
{
    setStrings(items);
}

void MenuText::setStrings(std::vector<std::string> strings, std::vector<Color> colors,
    std::vector<Color> outlineColors, std::vector<bool> animateOutlines,
    std::vector<int> outlineThicknesses)
{
    const int previous = active_child_;
    strings_ = std::move(strings);
    result_ = -1;

    clearChilds();
    int len = 0;
    int i = 0;

    // In dark mode, add extra vertical spacing to prevent box overlap
    int item_spacing = font_size_ + 1;
    if (Engine::uiStyle() == 1)
    {
        item_spacing = font_size_ + 9;
    }

    for (int i = 0; i < strings_.size(); ++i)
    {
        auto& str = strings_[i];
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
    h_ = (flat_size_ ? flat_size_->y : item_spacing) * strings_.size();

    childs_text_.clear();
    for (int i = 0; i < strings_.size(); i++)
    {
        childs_text_[strings_[i]] = childs_[i].get();
    }
    forceActiveChild(strings_.empty() ? -1 : std::clamp(previous, 0, static_cast<int>(strings_.size()) - 1));
}

void MenuText::setFlatStyle(int width, int rowHeight)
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

std::string MenuText::getStringFromResult(int i)
{
    if (i >= 0 && i < strings_.size())
    {
        return strings_[i];
    }
    return "";
}

int MenuText::getResultFromString(std::string str)
{
    for (int i = 0; i < strings_.size(); i++)
    {
        if (str == strings_[i])
        {
            return i;
        }
    }
    return -1;
}

void Menu::onPresentation()
{
    result_ = -1;
    active_child_ = start_;
    if (active_child_ < 0 || active_child_ >= childs_.size() || !childs_[active_child_]->getVisible() || !childs_[active_child_]->enabled())
    {
        active_child_ = -1;
        navigateFocus({ UiNavigation::Next });
    }
    forceActiveChild();
}

void Menu::checkActiveToResult()
{
    result_ = -1;
    if (active_child_ >= 0 && active_child_ < childs_.size() && getChild(active_child_)->getVisible() && getChild(active_child_)->enabled())
    {
        result_ = active_child_;
    }
}

UiTask<int> Menu::run(UiFlow& ui)
{
    UiScopeExit remember([this]
                         {
                             start_ = active_child_;
                         });
    co_return co_await ui.choose(*this);
}
