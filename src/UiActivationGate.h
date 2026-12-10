#ifndef KYS_SRC_UI_ACTIVATION_GATE_H
#define KYS_SRC_UI_ACTIVATION_GATE_H

#include <SDL3/SDL_events.h>
#include <cstdint>
#include <set>

// Physical press sequences are independent of UI generations; a release from a previous screen cannot confirm a new screen.
class UiActivationGate
{
public:
    void rejectHeld()
    {
        rejected_.insert(held_.begin(), held_.end());
    }

    void reset()
    {
        held_.clear();
        rejected_.clear();
    }

    void removeGamepad(SDL_JoystickID device)
    {
        const auto matches = [device](std::uint64_t key)
        {
            return key >> 62 == 2 && ((key & ~(std::uint64_t{ 3 } << 62)) >> 8) == device;
        };
        std::erase_if(held_, matches);
        std::erase_if(rejected_, matches);
    }

    bool observe(const SDL_Event& event, bool eligible)
    {
        std::uint64_t key{ };
        bool down{ };
        switch (event.type)
        {
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
            key = event.key.key;
            down = event.type == SDL_EVENT_KEY_DOWN;
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            key = (std::uint64_t{ 1 } << 62) | (std::uint64_t{ event.button.which } << 8) | event.button.button;
            down = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
            key = (std::uint64_t{ 2 } << 62) | (std::uint64_t{ event.gbutton.which } << 8) | event.gbutton.button;
            down = event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
            break;
        default:
            return eligible;
        }
        if (down)
        {
            held_.insert(key);
            if (!eligible)
            {
                rejected_.insert(key);
            }
            return eligible && !rejected_.contains(key);
        }
        const bool held = held_.erase(key) != 0;
        const bool rejected = rejected_.erase(key) != 0;
        return eligible && held && !rejected;
    }

private:
    std::set<std::uint64_t> held_;
    std::set<std::uint64_t> rejected_;
};

#endif // KYS_SRC_UI_ACTIVATION_GATE_H
