#pragma once

#include "BattleLogViewModel.h"
#include "UiOutput.h"
#include "UiScrollState.h"
#include "Widget.h"
#include <utility>

enum class BattleLogCommand
{
    Close,
    Pause,
    Resume
};

class BattleLogView final : public Widget
{
public:
    using Decision = BattleLogCommand;
    explicit BattleLogView(BattleLogViewModel model);

    UiOutput<BattleLogCommand>& commands()
    {
        return commands_;
    }

    UiOutput<Decision>& decisions()
    {
        return commands_;
    }

    void update(BattleLogViewModel model);

    const BattleLogFilter& filter() const
    {
        return filter_;
    }

    void setFilter(BattleLogFilter filter);

    bool followingLatest() const
    {
        return followLatest_;
    }

    void setFollowLatest(bool follow);

    std::size_t visibleEntryCount() const
    {
        return visible_.size();
    }

    SDL_FPoint scrollOffset() const
    {
        return scroll_.offset();
    }

    void draw() override;
    void onEvent(EngineEvent& event) override;
    PointerResult onPointerEvent(const PointerEvent& event) override;
    void onPointerInputReset() override;
    bool onConfirm() override;
    bool onCancel() override;

    std::uint64_t controlLayoutRevision() const override
    {
        return revision_;
    }

private:
    BattleLogViewModel model_;
    BattleLogFilter filter_;
    UiOutput<BattleLogCommand> commands_;
    UiScrollState scroll_;
    std::vector<std::size_t> visible_;
    bool followLatest_ = true;
    int focused_ = 6;
    int pressed_ = -1;
    int popup_ = -1;
    int popupSelection_{ };
    int popupFirst_{ };
    std::optional<SDL_FPoint> popupDragStart_;
    int popupDragFirst_{ };
    bool popupDragged_{ };
    std::vector<std::pair<int, std::string>> options_;
    std::uint64_t revision_{ };

    void rebuildEntries();
    void activate(int control);
    void openFilter(int filter);
    void selectFilter(int option);
    int hit(SDL_FPoint point) const;
    SDL_Rect popupFrame() const;
};
