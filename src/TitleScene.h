#ifndef KYS_SRC_TITLE_SCENE_H
#define KYS_SRC_TITLE_SCENE_H

#include "Menu.h"
#include "Widget.h"
#include "UiFlow.h"

class TitleScene : public Widget
{
public:
    [[nodiscard]] UiTask<void> run(UiFlow& ui);

    TitleScene();

private:
    enum class Action
    {
        ContinueAutoSave,
        NewGame,
        LoadSave,
        Changelog,
        Quit,
    };

    [[nodiscard]] UiTask<void> act(UiFlow& ui, Action action);

    virtual void drawBackground() override;

    bool hide_title_art_for_external_save_ = false;
};

#endif // KYS_SRC_TITLE_SCENE_H
