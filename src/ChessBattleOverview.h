#ifndef KYS_SRC_CHESS_BATTLE_OVERVIEW_H
#define KYS_SRC_CHESS_BATTLE_OVERVIEW_H

#include "UiFlow.h"
#include <set>
#include <string>

namespace KysChess
{
class ChessGameSession;

class BattleAssetPrefetch
{
public:
    explicit BattleAssetPrefetch(const ChessGameSession& session);
    ~BattleAssetPrefetch();
    BattleAssetPrefetch(const BattleAssetPrefetch&) = delete;
    BattleAssetPrefetch& operator=(const BattleAssetPrefetch&) = delete;

    void texture(const std::string& group, int id = -1) const;
    void groups(const std::set<std::string>& groupPaths) const;

private:
#ifdef __EMSCRIPTEN__
    int encounter_{};
#endif
};

[[nodiscard]] UiTask<int> showChessBattleOverview(
    UiFlow& ui, const ChessGameSession& session, bool startWhenReady = false,
    const BattleAssetPrefetch* prefetch = nullptr);
}

#endif // KYS_SRC_CHESS_BATTLE_OVERVIEW_H
