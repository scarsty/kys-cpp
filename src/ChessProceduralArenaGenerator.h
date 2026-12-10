#ifndef KYS_SRC_CHESS_PROCEDURAL_ARENA_GENERATOR_H
#define KYS_SRC_CHESS_PROCEDURAL_ARENA_GENERATOR_H

#include "ChessGameContent.h"
#include "Point.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace KysChess
{

enum class ProceduralArenaBiome
{
    PalaceCourtyard,
    MountainCave,
};

enum class ProceduralCellRole : std::uint8_t
{
    VoidExterior,
    CourtyardWalkable,
    MainHallCarpet,
    CombatLane,
    WallStructure,
    PropFootprint,
};

struct ProceduralPropPlacement
{
    int tileId{};
    int x{};
    int y{};
    int footprintW = 1;
    int footprintH = 1;
    std::string roleTag;
};

struct ProceduralArenaRequest
{
    std::uint64_t seed = 1;
    ProceduralArenaBiome biome = ProceduralArenaBiome::PalaceCourtyard;
    int battlefieldId = 900;
    int allySlots = 11;
    int enemySlots = 15;
};

struct ProceduralArenaResult
{
    ChessBattlefieldDefinition battlefield;
    std::vector<ProceduralCellRole> semanticGrid;
    std::vector<std::uint8_t> occupiedGrid;
    std::vector<Point> allySpawns;
    std::vector<Point> enemySpawns;
    std::vector<ProceduralPropPlacement> props;
};

class ChessProceduralArenaGenerator
{
public:
    static constexpr int kGridSize = 64;
    static constexpr int kCellCount = kGridSize * kGridSize;
    static constexpr int kMinSpawnSlots = 0;

    static std::optional<ProceduralArenaResult> generate(const ProceduralArenaRequest& request);
    static bool areAllSpawnsConnected(const ProceduralArenaResult& result);
};

}    // namespace KysChess

#endif // KYS_SRC_CHESS_PROCEDURAL_ARENA_GENERATOR_H
