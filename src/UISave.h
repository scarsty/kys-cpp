#pragma once
#include "Menu.h"
#include <array>

class UISave final : public MenuText
{
public:
    enum class Mode
    {
        Load,
        Save
    };

    explicit UISave(Mode mode);

private:
    UiTask<void> selectSlot(UiFlow ui, int selection);
    void draw() override;

    const Mode mode_;

    struct SlotDisplay
    {
        std::string timestamp;
        std::string status;
    };

    std::array<SlotDisplay, 5> slotDisplay_{ };
};
