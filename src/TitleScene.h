#pragma once
#include "Scene.h"
#include "Menu.h"
#include "UISave.h"

class UiSession;

class TitleScene : public Scene
{
public:
    TitleScene();
    ~TitleScene();

    virtual void draw() override;
    UiTask<void> play(UiSession& session);

private:
    std::shared_ptr<Menu> menu_;
    int battle_mode_ = 0;

    static int getTitleTextureID(int battle_mode);
    static int getTitleTextureY(int texture_id);
};

