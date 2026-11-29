#pragma once
#include <cstdint>
#include <string>

enum EngineEventType
{
    EVENT_FIRST, EVENT_KEY_DOWN, EVENT_KEY_UP, EVENT_TEXT_EDITING, EVENT_TEXT_INPUT,
    EVENT_MOUSE_MOTION, EVENT_MOUSE_BUTTON_DOWN, EVENT_MOUSE_BUTTON_UP, EVENT_MOUSE_WHEEL,
    EVENT_GAMEPAD_BUTTON_DOWN, EVENT_GAMEPAD_BUTTON_UP, EVENT_POINTER_CANCEL
};

// A value owned by the UI. Platform events and their borrowed strings end at the driver.
struct EngineEvent
{
    EngineEventType type{};
    std::uint32_t key{};
    int button{};
    bool touch{};
    float x{}, y{}, dx{}, dy{}, wheel{};
    std::string text;
};
