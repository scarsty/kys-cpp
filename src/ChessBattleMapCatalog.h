#ifndef KYS_SRC_CHESS_BATTLE_MAP_CATALOG_H
#define KYS_SRC_CHESS_BATTLE_MAP_CATALOG_H

#include "ChessGameContent.h"
#include "Point.h"

#include <string_view>

namespace KysChess
{

struct ChessRiversideMap
{
    static constexpr int BattleId = 140;
    static constexpr int BattlefieldId = 140;
    static constexpr int WaterTile = 179;
    static constexpr int BridgeTile = 515;
    static constexpr int FordTile = 516;
    static constexpr int ShorePropTileBase = 1167;

    static void addTo(ChessGameContentData& data);
};

struct ChessBattleMapCatalogEntry
{
    int battleId{};
    int enemyCapacity{};
    std::vector<Point> teammatePositions;
    std::vector<Point> allyClonePositions;
    std::string_view name;
    std::vector<Point> enemyClonePositions;
};

class ChessBattleMapCatalog
{
public:
    static const std::vector<ChessBattleMapCatalogEntry>& entries();
    static const ChessBattleMapCatalogEntry* find(int battleId);
    static std::vector<int> fittingMapIds(
        const ChessGameContent& content,
        int allyCount,
        int enemyCount);
    static std::string_view displayName(int battleId);
};

}

#endif // KYS_SRC_CHESS_BATTLE_MAP_CATALOG_H
