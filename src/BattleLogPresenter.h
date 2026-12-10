#ifndef KYS_SRC_BATTLE_LOG_PRESENTER_H
#define KYS_SRC_BATTLE_LOG_PRESENTER_H

#include "BattleLogViewModel.h"
#include "BattlePostBattleSummary.h"
#include "BattleReport.h"

class BattleLogPresenter
{
public:
    BattleLogViewModel present(const BattlePostBattleSummary& summary, const BattleReport& report) const;
};

bool battleLogEntryMatchesFilter(const BattleLogEntryView& entry, const BattleLogFilter& filter);
int countVisibleBattleLogEntries(const BattleLogViewModel& model, const BattleLogFilter& filter);

#endif // KYS_SRC_BATTLE_LOG_PRESENTER_H
