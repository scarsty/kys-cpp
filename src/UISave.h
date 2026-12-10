#ifndef KYS_SRC_UI_SAVE_H
#define KYS_SRC_UI_SAVE_H

#include "UiRegion.h"
#include "UiScreen.h"
#include <array>

class UISave final : public UiScreen<int>
{
public:
    enum class Mode
    {
        Load,
        Save
    };

    explicit UISave(Mode mode);

private:
    void refreshDisplay();
    UiTask<void> selectSlot(UiFlow ui, int selection);
    UiTask<void> exportSlot(UiFlow ui, int slot);
    UiTask<void> importSlot(UiFlow ui, int slot);
    void draw() override;

    const Mode mode_;

    struct SlotDisplay
    {
        std::string timestamp;
        std::string status;
    };

    struct SlotRow
    {
        UiRegion* main{ };
        UiRegion* exportButton{ };
        UiRegion* importButton{ };
    };

    std::array<SlotDisplay, 5> slotDisplay_{ };
    std::array<SlotRow, 5> slotRows_{ };
};

#endif // KYS_SRC_UI_SAVE_H
