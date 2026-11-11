#pragma once

#include "BattleLogViewModel.h"
#include "UiChoiceList.h"
#include "UiControls.h"
#include "UiOutput.h"
#include "UiRegion.h"
#include "UiScreen.h"
#include <utility>

enum class BattleLogCommand
{
    Close,
    Pause,
    Resume
};

class BattleLogView final : public UiScreen<BattleLogCommand>
{
public:
    explicit BattleLogView(BattleLogViewModel model);

    void update(BattleLogViewModel model);

    const BattleLogFilter& filter() const
    {
        return filter_;
    }

    void setFilter(BattleLogFilter filter);

    bool followingLatest() const
    {
        return body_->followingLatest();
    }

    void setFollowLatest(bool follow);

    std::size_t visibleEntryCount() const
    {
        return visible_.size();
    }

    SDL_FPoint scrollOffset() const
    {
        return body_->offset();
    }

    void draw() override;
    bool onNavigate(UiNavigation navigation) override;

    std::uint64_t controlLayoutRevision() const override
    {
        return revision_;
    }

private:
    BattleLogViewModel model_;
    BattleLogFilter filter_;
    UiScrollArea* body_{};
    std::vector<UiRegion*> buttons_;
    UiRegion* popupShield_{};
    UiChoiceList* popupList_{};
    Widget *focusedChild() override;
    std::vector<std::size_t> visible_;
    UiFocusGroup* actions_{};
    int popup_ = -1;
    std::vector<std::pair<int, std::string>> options_;
    std::uint64_t revision_{ };

    void rebuildEntries();
    void activate(int control);
    void openFilter(int filter);
    void selectFilter(int option);
    SDL_Rect popupFrame() const;
};
