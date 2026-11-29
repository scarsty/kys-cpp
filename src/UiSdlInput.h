#pragma once
#include "EngineEvent.h"
#include <SDL3/SDL_events.h>
#include <algorithm>
#include <cstdlib>
#include <map>
#include <optional>
#include <tuple>

struct UiSdlInput
{
    Uint32 type{};
    Uint64 timestamp{};
    Uint32 device{};
    int control{};
    int axisValue{};
    std::pair<SDL_TouchID, SDL_FingerID> contact{};
    struct Position { float x{}, y{}; } position;
    bool repeat{};
    EngineEvent input;

    explicit UiSdlInput(const SDL_Event& e) : type(e.type), timestamp(e.common.timestamp)
    {
        switch (type)
        {
        case SDL_EVENT_FINGER_DOWN:
        case SDL_EVENT_FINGER_MOTION:
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_CANCELED:
            contact = {e.tfinger.touchID, e.tfinger.fingerID};
            position = {e.tfinger.x, e.tfinger.y};
            input.dx = e.tfinger.dx;
            input.dy = e.tfinger.dy;
            break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            device = e.gaxis.which;
            control = e.gaxis.axis;
            axisValue = e.gaxis.value;
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            device = e.gdevice.which;
            break;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
            input.type = type == SDL_EVENT_KEY_DOWN ? EVENT_KEY_DOWN : EVENT_KEY_UP;
            input.key = e.key.key;
            device = e.key.which;
            control = e.key.scancode;
            repeat = e.key.repeat;
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            input.type = type == SDL_EVENT_MOUSE_BUTTON_DOWN ? EVENT_MOUSE_BUTTON_DOWN : EVENT_MOUSE_BUTTON_UP;
            device = e.button.which;
            input.touch = device == SDL_TOUCH_MOUSEID;
            input.button = control = e.button.button;
            input.x = e.button.x;
            input.y = e.button.y;
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
            input.type = type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ? EVENT_GAMEPAD_BUTTON_DOWN : EVENT_GAMEPAD_BUTTON_UP;
            device = e.gbutton.which;
            input.button = control = e.gbutton.button;
            break;
        case SDL_EVENT_MOUSE_MOTION:
            input.type = EVENT_MOUSE_MOTION;
            device = e.motion.which;
            input.touch = device == SDL_TOUCH_MOUSEID;
            input.x = e.motion.x;
            input.y = e.motion.y;
            input.dx = e.motion.xrel;
            input.dy = e.motion.yrel;
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            input.type = EVENT_MOUSE_WHEEL;
            input.wheel = e.wheel.y;
            break;
        case SDL_EVENT_TEXT_INPUT:
            input.type = EVENT_TEXT_INPUT;
            if (e.text.text) input.text = e.text.text;
            break;
        case SDL_EVENT_TEXT_EDITING:
            input.type = EVENT_TEXT_EDITING;
            if (e.edit.text) input.text = e.edit.text;
            break;
        }
    }
};

class UiInputFocus
{
public:
    void setFocused(bool focused) { focused_ = focused; }
    bool focused() const { return focused_; }

    void transition(Uint64 now)
    {
        cutoff_ = now;
        for (auto& [button, accepted] : held_) accepted = false;
        contacts_.clear();
        pointerContact_.reset();
        for (auto& [axis, sample] : axes_) sample.blocked = sample.value != 0;
    }

    bool held(EngineEventType kind, int control, std::optional<Uint32> device = {}) const
    {
        if (!focused_) return false;
        if (pointerContact_ && kind == EVENT_MOUSE_BUTTON_DOWN && control == SDL_BUTTON_LEFT &&
            (!device || *device == SDL_TOUCH_MOUSEID)) return true;
        return std::ranges::any_of(held_, [&](const auto& entry) {
            const auto& [type, id, code] = entry.first;
            return entry.second && type == kind && code == control && (!device || id == *device);
        });
    }

    bool accepts(const UiSdlInput& event)
    {
        // SDL's synthesized mouse-up cannot distinguish a release from a finger cancellation.
        // Route the original contact once its owner and its actual ending are known.
        if (event.input.touch || event.contact.first == SDL_MOUSE_TOUCHID || event.contact.first == SDL_PEN_TOUCHID)
            return false;
        const bool current = focused_ && (!event.timestamp || event.timestamp >= cutoff_);
        if (event.type == SDL_EVENT_FINGER_DOWN)
        {
            if (current) contacts_[event.contact] = event.position;
            return current;
        }
        if (event.type == SDL_EVENT_FINGER_MOTION)
        {
            auto contact = contacts_.find(event.contact);
            if (current && contact != contacts_.end()) contact->second = event.position;
            return current && contact != contacts_.end();
        }
        if (event.type == SDL_EVENT_FINGER_UP || event.type == SDL_EVENT_FINGER_CANCELED)
        {
            return contacts_.erase(event.contact) && current && event.type == SDL_EVENT_FINGER_UP;
        }
        if (event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION)
        {
            auto& sample = axes_[{event.device, event.control}];
            sample.value = std::abs(event.axisValue) < 6000 ? 0 : event.axisValue;
            if (sample.value == 0) sample.blocked = false;
            else if (!current) sample.blocked = true;
            return false;
        }
        if (event.type == SDL_EVENT_GAMEPAD_REMOVED)
        {
            std::erase_if(axes_, [&](const auto& entry) { return entry.first.first == event.device; });
            std::erase_if(held_, [&](const auto& entry) {
                const auto& [kind, device, code] = entry.first;
                return kind == EVENT_GAMEPAD_BUTTON_DOWN && device == event.device;
            });
            return false;
        }
        auto kind = event.input.type;
        bool down = true;
        switch (kind)
        {
        case EVENT_KEY_UP: kind = EVENT_KEY_DOWN; down = false; break;
        case EVENT_MOUSE_BUTTON_UP: kind = EVENT_MOUSE_BUTTON_DOWN; down = false; break;
        case EVENT_GAMEPAD_BUTTON_UP: kind = EVENT_GAMEPAD_BUTTON_DOWN; down = false; break;
        case EVENT_KEY_DOWN: case EVENT_MOUSE_BUTTON_DOWN: case EVENT_GAMEPAD_BUTTON_DOWN: break;
        default: return kind != EVENT_FIRST && current;
        }
        const auto button = std::tuple{kind, event.device, event.control};
        if (down)
        {
            // A non-repeat press starts a fresh gesture even if SDL lost the prior release on blur.
            if (!event.repeat) held_[button] = current;
            return current && held_[button];
        }
        auto gesture = held_.extract(button);
        return current && !gesture.empty() && gesture.mapped();
    }

    int axis(Uint32 device, int control) const
    {
        auto it = axes_.find({device, control});
        return focused_ && it != axes_.end() && !it->second.blocked ? it->second.value : 0;
    }

    const auto& contacts() const { return contacts_; }
    bool hasTouchPointer() const { return pointerContact_.has_value(); }

    std::optional<EngineEvent> touchPointer(const UiSdlInput& event, bool accepted, bool claimed, int width, int height)
    {
        EngineEvent pointer{.touch = true};
        if (event.type == SDL_EVENT_FINGER_DOWN)
        {
            if (!accepted || claimed || pointerContact_) return {};
            pointerContact_ = event.contact;
            pointer.type = EVENT_MOUSE_BUTTON_DOWN;
        }
        else
        {
            if (pointerContact_ != event.contact) return {};
            if (event.type == SDL_EVENT_FINGER_MOTION) pointer.type = EVENT_MOUSE_MOTION;
            else
            {
                pointerContact_.reset();
                pointer.type = accepted ? EVENT_MOUSE_BUTTON_UP : EVENT_POINTER_CANCEL;
            }
            if (!accepted && pointer.type != EVENT_POINTER_CANCEL) return {};
        }
        pointer.button = pointer.type == EVENT_MOUSE_MOTION ? 0 : SDL_BUTTON_LEFT;
        pointer.x = std::clamp(event.position.x * width, 0.f, float(std::max(0, width - 1)));
        pointer.y = std::clamp(event.position.y * height, 0.f, float(std::max(0, height - 1)));
        pointer.dx = event.input.dx * width;
        pointer.dy = event.input.dy * height;
        return pointer;
    }

private:
    std::optional<std::pair<SDL_TouchID, SDL_FingerID>> pointerContact_;
    struct Axis { int value{}; bool blocked{}; };
    std::map<std::pair<Uint32, int>, Axis> axes_;
    std::map<std::pair<SDL_TouchID, SDL_FingerID>, UiSdlInput::Position> contacts_;
    std::map<std::tuple<EngineEventType, Uint32, int>, bool> held_;
    Uint64 cutoff_{};
    bool focused_{true};
};
