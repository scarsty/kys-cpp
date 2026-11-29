#pragma once
#include "Button.h"
#include "RunNode.h"
#include <map>
#include <set>

struct UiSdlInput;

class VirtualStick : public RunNode
{
private:
    int w_, h_;
    std::shared_ptr<Button> button_up_, button_down_, button_left_, button_right_,
        button_a_, button_b_, button_x_, button_y_,
        button_lb_, button_rb_,
        button_view_, button_menu_, button_left_axis_, button_right_axis_;

    int left_axis_center_x_ = 0;
    int left_axis_center_y_ = 0;
    int right_axis_center_x_ = 0;
    int right_axis_center_y_ = 0;
    int left_axis_x_ = 0;
    int left_axis_y_ = 0;
    int right_axis_x_ = 0;
    int right_axis_y_ = 0;
    double axis_radius_ = 0;
    double previous_pinch_distance_ = 0;
    FPoint previous_pinch_center_{};
    using Contact = std::pair<SDL_TouchID, SDL_FingerID>;
    struct Press { Button* origin{}; Button* button{}; bool sampled{}; };
    std::map<Contact, Press> captured_;
    std::set<int> taps_;

public:
    VirtualStick();
    void sample();
    void cancelGestures();
    bool handleContact(const UiSdlInput& event, bool accepted);
    virtual void draw() override;
    virtual void onWindowResized() override;
    void setStyle(int style);    //0-使用方向键，1-使用左摇杆

private:
    void updateLayout();
    Button* controlAt(int x, int y) const;
};
