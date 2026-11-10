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

void Menu::onEvent(EngineEvent& event)
{
    navigateWithKeyboard(event);
}

void Menu::navigateWithKeyboard(EngineEvent& event)
{
    if (event.type != EVENT_KEY_DOWN)
    {
        return;
    }
    Direct direction = DIrectNone;
    if (ud_style_ == 0)
    {
        switch (event.key.key)
        {
        case K_LEFT:
        case K_A:
            direction = DirectLeft;
            break;
        case K_UP:
        case K_W:
            direction = DirectUp;
            break;
        case K_RIGHT:
        case K_D:
            direction = DirectRight;
            break;
        case K_DOWN:
        case K_S:
            direction = DirectDown;
            break;
        default:
            break;
        }
    }
    else
    {
        if (event.key.key == K_PAGEUP)
        {
            direction = DirectUp;
        }
        if (event.key.key == K_PAGEDOWN)
        {
            direction = DirectDown;
        }
    }
    navigate(direction);
}

void Menu::onInputStateTick()
{
    navigateWithGamepad();
}

void Menu::navigateWithGamepad()
{
    if (ud_style_ != 0)
    {
        return;
    }
    auto* engine = Engine::getInstance();
    Direct direction = DIrectNone;
    if (lr_style_ == 0)
    {
        if (engine->gameControllerGetButton(GAMEPAD_BUTTON_DPAD_UP))
        {
            direction = DirectUp;
        }
        if (engine->gameControllerGetButton(GAMEPAD_BUTTON_DPAD_DOWN))
        {
            direction = DirectDown;
        }
        if (engine->gameControllerGetButton(GAMEPAD_BUTTON_DPAD_LEFT))
        {
            direction = DirectLeft;
        }
        if (engine->gameControllerGetButton(GAMEPAD_BUTTON_DPAD_RIGHT))
        {
            direction = DirectRight;
        }
    }
    else
    {
        if (engine->gameControllerGetButton(GAMEPAD_BUTTON_RIGHT_SHOULDER))
        {
            direction = DirectRight;
        }
        if (engine->gameControllerGetButton(GAMEPAD_BUTTON_LEFT_SHOULDER))
        {
            direction = DirectLeft;
        }
    }
    if (direction == DIrectNone)
    {
        return;
    }
    engine->setInterValControllerPress(200);
    navigate(direction);
}

void Menu::navigate(Direct direction)
{
    if (direction == DIrectNone || childs_.empty())
    {
        return;
    }
    const bool restore = checkAllNormal();
    if (active_child_ < 0 || active_child_ >= childs_.size() || !childs_[active_child_]->getVisible())
    {
        active_child_ = findFristVisibleChild();
    }
    else if (!restore)
    {
        active_child_ = findNextVisibleChild(active_child_, direction);
    }
    forceActiveChild();
    for (int i = 0; i < static_cast<int>(childs_.size()); ++i)
    {
        if (auto button = std::dynamic_pointer_cast<Button>(childs_[i]))
        {
            button->setFlatFocused(i == active_child_);
        }
    }
}

Widget::PointerResult Menu::onPointerEvent(const PointerEvent& event)
{
    if (event.phase == PointerPhase::Motion || event.phase == PointerPhase::ButtonDown)
        for (const auto& child : childs_)
            if (auto button = std::dynamic_pointer_cast<Button>(child)) button->setFlatFocused(false);
    if (event.phase == PointerPhase::Cancel)
    {
        onPointerInputReset();
        return menuContainerPointerResult(event);
    }

    const int childCount = static_cast<int>(childs_.size());
    const int pressedChild = menuPointerPressedChild(
        event,
        childCount,
        [&](int index)
        {
            return childs_[index]->inSideUi(event.uiPosition.x, event.uiPosition.y);
        });
    if (pressedChild >= 0)
    {
        active_child_ = pressedChild;
        for (int i = 0; i < childCount; ++i)
        {
            childs_[i]->setState(i == pressedChild ? NodePress : NodeNormal);
        }
    }
    return menuContainerPointerResult(event);
}

void Menu::onPointerInputReset()
{
    const int childCount = static_cast<int>(childs_.size());
    for (int i = 0; i < childCount; ++i)
    {
        childs_[i]->setState(menuChildStateAfterPointerReset(i, active_child_));
    }
}

void Menu::arrange(int x, int y, int inc_x, int inc_y)
{
    for (auto c : childs_)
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
    return result_ >= 0 && decisions_.publish(result_) == UiPublishResult::Accepted;
}

bool Menu::onCancel()
{
    return completeWithResult(-1);
}

bool Menu::checkAllNormal()
{
    bool all_normal = true;
    for (auto c : childs_)
    {
        if (c->getVisible() && c->getState() != NodeNormal)
        {
            all_normal = false;
            break;
        }
    }
    return all_normal;
}

bool Menu::checkAllMouseNotIn()
{
    bool all_not_in = true;
    for (auto c : childs_)
    {
        if (c->getVisible() && c->mouseIn())
        {
            all_not_in = false;
            break;
        }
    }
    return all_not_in;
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
        auto b = std::make_shared<Button>();
        addChild(b, 0, i * item_spacing);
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
        childs_text_[strings_[i]] = childs_[i];
    }
    forceActiveChild(strings_.empty() ? -1 : std::clamp(previous, 0, static_cast<int>(strings_.size()) - 1));
}

void MenuText::setFlatStyle(int width, int rowHeight)
{
    flat_size_ = SDL_Point{width, rowHeight};
    setHaveBox(false);
    for (int i = 0; i < getChildCount(); ++i)
    {
        auto button = std::dynamic_pointer_cast<Button>(childs_[i]);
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
    if (active_child_ < 0 || active_child_ >= childs_.size() || !childs_[active_child_]->getVisible())
    {
        active_child_ = findFristVisibleChild();
    }
    forceActiveChild();
}

void Menu::checkActiveToResult()
{
    result_ = -1;
    if (active_child_ >= 0 && active_child_ < childs_.size() && getChild(active_child_)->getState() == NodePress)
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
