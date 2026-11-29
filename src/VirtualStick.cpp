#include "VirtualStick.h"
#include "UiSession.h"
#include "Button.h"
#include "GameUtil.h"
#include "Menu.h"
#include "ShowExp.h"
#include "TextureManager.h"

#include "BattleSceneHades.h"
#include "BattleSceneSekiro.h"
#include "MainScenePaper.h"

VirtualStick::VirtualStick()
{
    Engine::getInstance()->getUISize(w_, h_);

    auto addButton = [this](std::shared_ptr<Button>& b, int id, int x, int y, int buttonid)
    {
        b = std::make_shared<Button>("title", id);
        b->setAlpha(128);
        b->button_id_ = buttonid;
        if (auto texture = TextureManager::getInstance()->getTexture("title", id))
        {
            texture->load();
            b->setSize(texture->w, texture->h);
        }
        addChild(b, x, y);
    };

    {
        int x = w_ * 0.1;
        int y = h_ * 0.65;
        int r = h_ * 0.1;
        addButton(button_up_, 312, x, y - r, SDL_GAMEPAD_BUTTON_DPAD_UP);
        addButton(button_down_, 312, x, y + r, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
        addButton(button_left_, 312, x - r, y, SDL_GAMEPAD_BUTTON_DPAD_LEFT);
        addButton(button_right_, 312, x + r, y, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
    }

    {
        int x = w_ * 0.8;
        int y = h_ * 0.65;
        int r = h_ * 0.15;
        addButton(button_a_, 300, x, y + r, GAMEPAD_BUTTON_SOUTH);
        addButton(button_b_, 302, x + r, y, GAMEPAD_BUTTON_EAST);
        addButton(button_x_, 304, x - r, y, GAMEPAD_BUTTON_WEST);
        addButton(button_y_, 306, x, y - r, GAMEPAD_BUTTON_NORTH);
    }
    //addButton(button_lb_, 300, w_ * 0.1, h_ * 0.5, GAMEPAD_BUTTON_LEFT_SHOULDER);
    //addButton(button_rb_, 302, w_ * 0.1, h_ * 0.8, GAMEPAD_BUTTON_RIGHT_SHOULDER);
    addButton(button_left_axis_, 320, w_ * 0.04, h_ * 0.5, GAMEPAD_BUTTON_LEFT_STICK);
    addButton(button_right_axis_, 320, w_ * 0.82, h_ * 0.08, GAMEPAD_BUTTON_RIGHT_STICK);
    button_left_axis_->setVisible(false);
    button_right_axis_->setVisible(false);

    addButton(button_view_, 310, w_ * 0.4 - 25, h_ * 0.9, GAMEPAD_BUTTON_BACK);
    addButton(button_menu_, 308, w_ * 0.6 - 25, h_ * 0.9, GAMEPAD_BUTTON_START);
    updateLayout();
    setStyle(UiSession::current().findView<BattleSceneAct>() ? 1 : 0);
}

void VirtualStick::onWindowResized()
{
    updateLayout();
    RunNode::onWindowResized();
}

void VirtualStick::updateLayout()
{
    Engine::getInstance()->getUISize(w_, h_);
    int x = static_cast<int>(w_ * 0.1);
    int y = static_cast<int>(h_ * 0.65);
    int r = static_cast<int>(h_ * 0.1);
    button_up_->setPosition(x, y - r);
    button_down_->setPosition(x, y + r);
    button_left_->setPosition(x - r, y);
    button_right_->setPosition(x + r, y);

    x = static_cast<int>(w_ * 0.8);
    y = static_cast<int>(h_ * 0.65);
    r = static_cast<int>(h_ * 0.15);
    button_a_->setPosition(x, y + r);
    button_b_->setPosition(x + r, y);
    button_x_->setPosition(x - r, y);
    button_y_->setPosition(x, y - r);

    button_left_axis_->setPosition(static_cast<int>(w_ * 0.04), static_cast<int>(h_ * 0.5));
    button_right_axis_->setPosition(static_cast<int>(w_ * 0.82), static_cast<int>(h_ * 0.08));
    button_view_->setPosition(static_cast<int>(w_ * 0.4 - 25), static_cast<int>(h_ * 0.9));
    button_menu_->setPosition(static_cast<int>(w_ * 0.6 - 25), static_cast<int>(h_ * 0.9));

    int width, height;
    button_left_axis_->getSize(width, height);
    left_axis_center_x_ = static_cast<int>(width / 2 + w_ * 0.04);
    left_axis_center_y_ = static_cast<int>(height / 2 + h_ * 0.5);
    right_axis_center_x_ = static_cast<int>(width / 2 + w_ * 0.82);
    right_axis_center_y_ = static_cast<int>(height / 2 + h_ * 0.08);
    axis_radius_ = width / 2;
}

void VirtualStick::cancelGestures()
{
    previous_pinch_distance_ = 0;
    captured_.clear();
    taps_.clear();
    setStyle(UiSession::current().findView<BattleSceneAct>() ? 1 : 0);
    auto* engine = Engine::getInstance();
    engine->clearGameControllerButton();
    engine->clearGameControllerAxis();
    engine->setTouchPinchScale(1);
    engine->setTouchCameraPan(0, 0);
}

Button* VirtualStick::controlAt(int x, int y) const
{
    for (const auto& child : childs_)
    {
        auto* button = static_cast<Button*>(child.get());
        if (!button->getVisible()) continue;
        if (button == button_left_axis_.get() || button == button_right_axis_.get())
        {
            bool left = button == button_left_axis_.get();
            if (std::hypot(x - (left ? left_axis_center_x_ : right_axis_center_x_),
                           y - (left ? left_axis_center_y_ : right_axis_center_y_)) < axis_radius_ * 1.5)
                return button;
        }
        else
        {
            int bx, by, width, height;
            button->getPosition(bx, by);
            button->getSize(width, height);
            if (x >= bx && x < bx + width && y >= by && y < by + height) return button;
        }
    }
    return nullptr;
}

bool VirtualStick::handleContact(const UiSdlInput& event, bool accepted)
{
    if (!accepted)
    {
        if (event.type == SDL_EVENT_FINGER_CANCELED || event.type == SDL_EVENT_FINGER_UP)
        {
            captured_.erase(event.contact);
            previous_pinch_distance_ = 0;
        }
        return false;
    }
    auto* engine = Engine::getInstance();
    int w, h, x, y;
    engine->getWindowSize(w, h);
    auto* button = engine->windowToUISpace(int(event.position.x * w), int(event.position.y * h), x, y, false)
        ? controlAt(x, y) : nullptr;
    if (event.type == SDL_EVENT_FINGER_DOWN)
    {
        if (button) captured_[event.contact] = {button, button};
        return button != nullptr;
    }
    auto it = captured_.find(event.contact);
    if (it == captured_.end()) return false;
    auto& press = it->second;
    if (button != press.button) press = {press.origin, button};
    if (event.type != SDL_EVENT_FINGER_UP) return true;
    const bool sampled = press.sampled;
    const bool releasedOrigin = button == press.origin;
    captured_.erase(it);
    if (!button || !releasedOrigin || button == button_left_axis_.get() || button == button_right_axis_.get()) return true;
    if (std::ranges::any_of(captured_, [button](const auto& entry) { return entry.second.button == button; })) return true;

    auto& session = UiSession::current();
    const bool confirm = button == button_a_.get();
    const bool cancel = button == button_b_.get();
    if (button == button_menu_.get() || button == button_view_.get() ||
        ((confirm || cancel) && (!session.findView<BattleSceneAct>() || session.findView<MenuText>() ||
                                 (confirm && session.findView<ShowExp>()))))
        session.releaseVirtualButton(button->button_id_);
    if (!sampled)
        taps_.insert(button->button_id_); // A tap between ticks still reaches held-button gameplay for one tick.
    return true;
}

void VirtualStick::sample()
{
    auto battle_act = UiSession::current().findView<BattleSceneAct>();
    auto battle = UiSession::current().findView<BattleScene>();
    auto main_paper = UiSession::current().findView<MainScenePaper>();
    bool is_action = battle_act != nullptr;
    bool is_paper = is_action && battle_act->usePaperPresentation();
    bool is_turn_based_paper = battle && !is_action
        && GameUtil::getInstance()->getInt("game", "battle_presentation", 0) != 0;
    bool is_any_paper = is_paper || is_turn_based_paper || main_paper != nullptr;
    auto engine = Engine::getInstance();
    engine->setTouchPinchScale(1.0f);
    engine->setTouchCameraPan(0, 0);
    engine->clearGameControllerButton();
    engine->clearGameControllerAxis();
    left_axis_x_ = 0;
    left_axis_y_ = 0;
    right_axis_x_ = 0;
    right_axis_y_ = 0;
    for (auto& child : childs_) child->state_ = NodeNormal;
    for (int button : taps_) engine->setGameControllerButton(button, 1);
    taps_.clear();
    bool pinch_active = false;
    std::vector<std::pair<int, int>> pinch_points;
    int windowW, windowH;
    engine->getWindowSize(windowW, windowH);
    for (const auto& [contact, position] : UiSession::current().inputFocus().contacts())
    {
        int x = 0;
        int y = 0;
        if (!engine->windowToUISpace(
            static_cast<int>(position.x * windowW),
            static_cast<int>(position.y * windowH),
            x,
            y,
            false))
        {
            continue;
        }
        auto it = captured_.find(contact);
        if (it == captured_.end())
        {
            pinch_points.emplace_back(x, y);
            continue;
        }
        auto* button = it->second.button;
        if (!button) continue;
        button->state_ = NodePress;
        it->second.sampled = true;
        if (button == button_left_axis_.get() || button == button_right_axis_.get())
        {
            const bool left = button == button_left_axis_.get();
            int cx = left ? left_axis_center_x_ : right_axis_center_x_;
            int cy = left ? left_axis_center_y_ : right_axis_center_y_;
            engine->setGameControllerAxis(left ? SDL_GAMEPAD_AXIS_LEFTX : SDL_GAMEPAD_AXIS_RIGHTX,
                GameUtil::clamp((x - cx) * 30000 / axis_radius_, -30000, 30000));
            engine->setGameControllerAxis(left ? SDL_GAMEPAD_AXIS_LEFTY : SDL_GAMEPAD_AXIS_RIGHTY,
                GameUtil::clamp((y - cy) * 30000 / axis_radius_, -30000, 30000));
            (left ? left_axis_x_ : right_axis_x_) = x;
            (left ? left_axis_y_ : right_axis_y_) = y;
        }
        else engine->setGameControllerButton(button->button_id_, 1);
    }
    if (is_any_paper && pinch_points.size() >= 2)
    {
        auto [x0, y0] = pinch_points[0];
        auto [x1, y1] = pinch_points[1];
        double distance = std::hypot(double(x1 - x0), double(y1 - y0));
        FPoint center = { (x0 + x1) * 0.5f, (y0 + y1) * 0.5f };
        if (previous_pinch_distance_ > 0 && distance > 0)
        {
            engine->setTouchPinchScale(std::clamp(float(distance / previous_pinch_distance_), 0.94f, 1.06f));
            engine->setTouchCameraPan(center.x - previous_pinch_center_.x, center.y - previous_pinch_center_.y);
        }
        previous_pinch_distance_ = distance;
        previous_pinch_center_ = center;
        pinch_active = true;
    }
    if (!pinch_active)
    {
        previous_pinch_distance_ = 0;
        previous_pinch_center_ = {};
    }
}

void VirtualStick::draw()
{
    auto draw_axis = [](int x, int y)
    {
        if (x > 0 && y > 0)
        {
            auto t = TextureManager::getInstance()->getTexture("title", 312);
            TextureManager::getInstance()->renderTexture("title", 312, x - t->w / 2, y - t->h / 2, { { 255, 255, 255, 255 }, 128 });
        }
    };
    draw_axis(left_axis_x_, left_axis_y_);
    draw_axis(right_axis_x_, right_axis_y_);
}

void VirtualStick::setStyle(int style)
{
    if (style == 0)
    {
        button_up_->setVisible(true);
        button_down_->setVisible(true);
        button_left_->setVisible(true);
        button_right_->setVisible(true);
        button_left_axis_->setVisible(false);
        button_right_axis_->setVisible(false);
    }
    else
    {
        button_up_->setVisible(false);
        button_down_->setVisible(false);
        button_left_->setVisible(false);
        button_right_->setVisible(false);
        button_left_axis_->setVisible(true);
        button_right_axis_->setVisible(false);
    }
}
