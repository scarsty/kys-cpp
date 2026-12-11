#include "GameSave.h"
#include "ChessUiCommon.h"
#include "MainScene.h"
#include "Save.h"
#include "ScenePreloader.h"
#include "SubScene.h"
#include "UiFlow.h"

UiTask<bool> loadGame(UiFlow& ui, int slot)
{
    auto* sub_scene = ui.inGame() ? ui.game().location : nullptr;
    auto save = Save::getInstance();
    auto main_scene = MainScene::getInstance();
    bool loadSucceeded{ };
    {
        ScenePreloader::Loading loading(ui, "讀取中...");
        co_await loading.presented();
        loadSucceeded = save->load(slot);
        if (loadSucceeded)
        {
            ScenePreloader::preloadSubSceneAssets(53);
            if (save->InSubMap >= 0 && save->InSubMap != 53)
            {
                ScenePreloader::preloadSubSceneAssets(save->InSubMap);
            }
        }
    }
    if (loadSucceeded)
    {
        main_scene->setManPosition(save->MainMapX, save->MainMapY);
        main_scene->setTowards(save->FaceTowards);
        if (save->InSubMap >= 0)
        {
            if (sub_scene)
            {
                sub_scene->forceJumpSubScene(save->InSubMap, save->SubMapX, save->SubMapY);
                if (sub_scene->getMapId() == save->InSubMap)
                {
                    sub_scene->setTowards(save->FaceTowards);
                }
            }
            else
            {
                main_scene->requestSubScene({ .mapId = save->InSubMap,
                    .position = { save->SubMapX, save->SubMapY },
                    .facing = save->FaceTowards });
            }
        }
        else
        {
            if (sub_scene)
            {
                sub_scene->forceExit();
            }
        }
        co_return true;
    }
    else
    {
        co_await KysChess::showChessMessage(ui, "存檔讀取失敗！");
    }
    co_return false;
}

void saveGame(UiFlow& ui, int slot)
{
    auto* sub_scene = ui.inGame() ? ui.game().location : nullptr;
    auto save = Save::getInstance();
    auto main_scene = MainScene::getInstance();
    main_scene->getManPosition(save->MainMapX, save->MainMapY);
    if (sub_scene)
    {
        sub_scene->getManPosition(save->SubMapX, save->SubMapY);
        save->InSubMap = sub_scene->getMapId();
        save->FaceTowards = sub_scene->getTowards();
    }
    else
    {
        save->InSubMap = -1;
        save->FaceTowards = main_scene->getTowards();
    }
    save->save(slot);
}
