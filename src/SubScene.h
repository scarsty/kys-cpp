#pragma once
#include "Cloud.h"
#include "Save.h"
#include "Scene.h"
#include "UiCommand.h"
#include "UiFlow.h"

#include <memory>
#include <string>
#include <vector>

namespace KysChess
{
class ChessMod;
}

class SubScene : public Scene
{
public:
    UiOutput<UiCommand>& commands()
    {
        return commands_;
    }

    [[nodiscard]] UiTask<int> run(UiFlow& ui);
    void onEvent(EngineEvent& event) override;

    bool onConfirm() override
    {
        commands_.publish({ UiCommand::Kind::Interact });
        return true;
    }

    [[nodiscard]] UiTask<void> handleAction(UiFlow& ui, UiCommand action);

    [[nodiscard]] UiTask<void> advance(UiFlow& ui, EngineEvent& event);

    SubScene(int id);
    virtual ~SubScene();

    int view_x_ = 0, view_y_ = 0;

    int const MAN_PIC_0 = 2501;     //初始场景主角图偏移量
    int const MAN_PIC_COUNT = 7;    //单向主角图张数
    int submap_id_;                 //场景号

    SubMapInfo* submap_info_;

    int exit_music_;

    int force_man_pic_ = -1;

    int force_begin_event_ = -1;

    std::unique_ptr<KysChess::ChessMod> chess_mod_;
    std::shared_ptr<CloudGroup> cloud_group_;

    SDL_Rect preparation_button_{ 1032, 20, 216, 60 };

    SubMapInfo* getMapInfo() { return submap_info_; }

    void changeExitMusic(int m) { exit_music_ = m; }

    void setID(int id);

    //注意视角和主角的位置可能不一样
    void setViewPosition(int x, int y)
    {
        view_x_ = x;
        view_y_ = y;
    }

    void setManViewPosition(int x, int y)
    {
        setManPosition(x, y);
        setViewPosition(x, y);
    }

    virtual void drawBackground() override;

    PointerResult onPointerEvent(const PointerEvent& event) override;
    virtual void backRun() override;

    virtual bool onCancel() override;
    virtual bool onContextMenu() override;

    void tryWalk(int x, int y);

    //第三个参数为朝向
    [[nodiscard]] UiTask<bool> checkEvent(UiFlow& ui, int x, int y, int tw = Towards_None, int item_id = -1);

    //第一类事件，主动触发
    [[nodiscard]] UiTask<bool> checkEvent1(UiFlow& ui, int x, int y, int tw)
    {
        co_return co_await checkEvent(ui, x, y, tw, -1);
    }

    //第二类事件，物品触发
    [[nodiscard]] UiTask<bool> checkEvent2(UiFlow& ui, int x, int y, int tw, int item_id)
    {
        co_return co_await checkEvent(ui, x, y, tw, item_id);
    }

    //第三类事件，经过触发
    [[nodiscard]] UiTask<bool> checkEvent3(UiFlow& ui, int x, int y)
    {
        co_return co_await checkEvent(ui, x, y, Towards_None, -1);
    }

    virtual bool isBuilding(int x, int y);
    bool isWater(int x, int y);
    bool isCanPassEvent1(int x, int y);
    bool isCannotPassEvent(int x, int y);
    bool isFall(int x, int y);
    bool isExit(int x, int y);
    bool isJumpSubScene(int x, int y);

    virtual bool isOutScreen(int x, int y) override;
    virtual bool canWalk(int x, int y) override;

    int calManPic() { return MAN_PIC_0 + towards_ * MAN_PIC_COUNT + step_; }    //每个方向的第一张是静止图

    void forceManPic(int pic) { force_man_pic_ = pic; }

    void forceExit();
    void forceJumpSubScene(int submap_id, int x, int y);

    [[nodiscard]] UiTask<void> openQuickChessMenu(UiFlow& ui);

    void setForceBeginEvent(int e) { force_begin_event_ = e; }

    void fillEarth();

    void reDrawEarthTexture();

private:
    UiOutput<UiCommand> commands_;

    SubScene();
};
