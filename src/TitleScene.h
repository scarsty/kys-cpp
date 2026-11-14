#pragma once
#include "Menu.h"
#include "Widget.h"
#include "UiFlow.h"

class TitleScene : public Widget
{
public:
    [[nodiscard]] UiTask<void> run(UiFlow& ui);

    TitleScene();

private:
    [[nodiscard]] UiTask<void> act(UiFlow& ui, int r);

    virtual void drawBackground() override;

    std::unique_ptr<MenuText> menu_;

    int battle_mode_ = 0;
    bool hide_title_art_for_external_save_ = false;
#ifdef __EMSCRIPTEN__
    bool overlay_dismissed_ = false;
#endif

    [[nodiscard]] UiTask<void> runExternalSaveFlow(UiFlow& ui);
    [[nodiscard]] UiTask<int> promptExternalSaveSlot(UiFlow& ui);
    [[nodiscard]] UiTask<int> promptExternalSaveAction(UiFlow& ui, int slot);
    [[nodiscard]] UiTask<void> exportExternalSaveSlot(UiFlow& ui, int slot);
    [[nodiscard]] UiTask<void> importExternalSaveSlot(UiFlow& ui, int slot);
};
