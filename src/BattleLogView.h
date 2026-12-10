#ifndef KYS_SRC_BATTLE_LOG_VIEW_H
#define KYS_SRC_BATTLE_LOG_VIEW_H

#include "BattleLogViewModel.h"
#include "UiChoiceList.h"
#include "UiControls.h"
#include "UiRegion.h"
#include "UiScreen.h"
#include <utility>

class BattleLogView final : public UiScreen<int>
{
public:
    explicit BattleLogView(BattleLogViewModel model);

    void update(BattleLogViewModel model);

    Widget& pauseButton() { return *actions_->getChild(11); }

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

    UiPoint scrollOffset() const
    {
        return body_->offset();
    }

private:
    void draw() override;
    bool onNavigate(UiNavigation navigation) override;

    BattleLogViewModel model_;
    BattleLogFilter filter_;
    UiScrollArea* body_{};
    UiRegion* popupShield_{};
    UiChoiceList* popupList_{ };
    std::vector<std::size_t> visible_;
    UiFocusGroup* actions_{};
    int popup_ = -1;
    std::vector<std::pair<int, std::string>> options_;

    void rebuildEntries();
    UiTask<void> activateControl(int control);
    void openFilter(int filter);
    void closeFilter();
    void selectFilter(int option);
    UiRect popupFrame() const;
};

#endif // KYS_SRC_BATTLE_LOG_VIEW_H
