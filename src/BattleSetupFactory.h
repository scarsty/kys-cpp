#ifndef KYS_SRC_BATTLE_SETUP_FACTORY_H
#define KYS_SRC_BATTLE_SETUP_FACTORY_H

#include "BattlefieldData.h"
#include "PreparedChessBattle.h"
#include "battle/BattleRuntimeSession.h"

#include <vector>

namespace KysChess
{

class BattleSetupFactory
{
public:
    static bool mapCanFit(const ChessGameContent& content, int mapId,
        int allyRequiredSlots, int enemyRequiredSlots);
    static int requiredFormationSlots(
        const PreparedChessBattle& prepared,
        int team);

    static void populateBaseFormation(
        PreparedChessBattle& prepared,
        const ChessGameContent& content);

    static std::vector<PreparedChessBattleUnit> resolvePreparedFormation(
        const PreparedChessBattle& prepared,
        const ChessGameContent& content);

    static Battle::BattleRuntimeSessionCreationInput build(
        const PreparedChessBattle& prepared,
        const ChessGameContent& content,
        int maximumFrames);
};

}    //namespace KysChess

#endif // KYS_SRC_BATTLE_SETUP_FACTORY_H
