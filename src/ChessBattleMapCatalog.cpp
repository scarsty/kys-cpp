#include "ChessBattleMapCatalog.h"
#include "BattlefieldData.h"
#include "ChessPvp.h"

#include <algorithm>
#include <array>
#include <cassert>

namespace KysChess
{

namespace
{

const std::array<Point, 15> kRiversideEnemyPositions{{
    {26, 27}, {24, 37}, {26, 29}, {24, 39},
    {24, 26}, {22, 36}, {24, 29}, {22, 39},
    {23, 31}, {23, 33}, {23, 35}, {22, 26}, {22, 29}, {20, 35}, {20, 38},
}};

}

void ChessRiversideMap::addTo(ChessGameContentData& data)
{
    constexpr int grid = BattlefieldData::CoordinateCount;
    constexpr int cells = grid * grid;
    constexpr int grass = 35;
    constexpr int packedEarth = 2;
    constexpr int timberRail = 1430;
    // The packer uses the same material grid: grass, dirt, water, ford, boards, and rail on boards.
    constexpr std::string_view groundLayout =
#include "ChessRiversideTerrain.inc"
        ;
    static_assert(groundLayout.size() == grid * (grid + 1));
    ChessBattlefieldDefinition field{ .id = BattlefieldId, .layers = std::vector<std::int16_t>(2 * cells) };

    for (int y = 0; y < grid; ++y)
    {
        for (int x = 0; x < grid; ++x)
        {
            const int cell = x + y * grid;
            switch (groundLayout[x + y * (grid + 1)])
            {
            case 'R':
                field.layers[cells + cell] = timberRail * 2;
                [[fallthrough]];
            case 'B': field.layers[cell] = BridgeTile * 2; break;
            case 'F': field.layers[cell] = FordTile * 2; break;
            case 'W': field.layers[cell] = WaterTile * 2; break;
            case 'D': field.layers[cell] = packedEarth * 2; break;
            case 'G': field.layers[cell] = grass * 2; break;
            default: assert(false && "Invalid riverside terrain character"); break;
            }
        }
    }

    // Keep the crossings, their approaches, and the reserve routes free of scenery.
    struct Prop { Point cell; int tile; };
    constexpr int tree = 1400;
    constexpr int ginkgo = 1404;
    constexpr int reeds = 1143;
    constexpr int cattails = ShorePropTileBase;
    constexpr int driftwood = ShorePropTileBase + 1;
    constexpr int mooringStake = ShorePropTileBase + 2;
    constexpr int seedGrass = ShorePropTileBase + 3;
    static const std::array props{
        Prop{{24, 21}, tree}, Prop{{22, 23}, ginkgo}, Prop{{26, 22}, reeds}, Prop{{27, 24}, mooringStake},
        Prop{{39, 22}, ginkgo}, Prop{{42, 24}, tree}, Prop{{36, 23}, reeds}, Prop{{37, 24}, seedGrass},
        Prop{{27, 32}, reeds}, Prop{{26, 34}, driftwood}, Prop{{35, 32}, reeds}, Prop{{36, 34}, cattails},
        Prop{{25, 41}, seedGrass}, Prop{{26, 40}, reeds}, Prop{{21, 42}, tree}, Prop{{23, 44}, ginkgo},
        Prop{{35, 41}, reeds}, Prop{{37, 41}, driftwood}, Prop{{44, 42}, ginkgo}, Prop{{46, 45}, tree},
        Prop{{25, 15}, tree}, Prop{{22, 17}, tree}, Prop{{39, 17}, tree}, Prop{{37, 19}, reeds},
        Prop{{22, 48}, tree}, Prop{{21, 50}, ginkgo}, Prop{{34, 45}, reeds}, Prop{{36, 47}, tree},
    };
    for (const auto& prop : props)
    {
        const int cell = prop.cell.x + prop.cell.y * grid;
        assert(field.layers[cell] != WaterTile * 2 && field.layers[cells + cell] == 0);
        field.layers[cells + cell] = static_cast<std::int16_t>(prop.tile * 2);
    }

    const auto& formation = *ChessBattleMapCatalog::find(BattleId);
    ChessBattleMapDefinition map{ .id = BattleId, .battlefieldId = BattlefieldId, .musicId = 7,
        .name = std::string(formation.name) };
    for (const auto& point : formation.teammatePositions)
    {
        map.teammateX.push_back(point.x);
        map.teammateY.push_back(point.y);
    }
    for (const auto& point : kRiversideEnemyPositions)
    {
        map.enemyX.push_back(point.x);
        map.enemyY.push_back(point.y);
    }
    assert(!data.battleMaps.contains(BattleId) && !data.battlefields.contains(BattlefieldId));
    data.battleMaps.emplace(map.id, std::move(map));
    data.battlefields.emplace(field.id, std::move(field));
}

const std::vector<ChessBattleMapCatalogEntry>& ChessBattleMapCatalog::entries()
{
    static const std::vector<ChessBattleMapCatalogEntry> maps{
        {
            6,
            10,
            {{30, 39}, {32, 37}, {32, 34}, {28, 32}, {22, 21}, {22, 18},
             {32, 36}, {32, 35}, {22, 20}, {22, 19}, {32, 38}},
            {{31, 39}, {31, 38}, {31, 37}},
            "迷洞巷戰",
            {{23, 35}, {24, 35}, {24, 37}},
        },
        // Disabled from rotation: enemies surround the player on all sides, making the opening too punishing.
        // {
        //     13,
        //     20,
        //     {{25, 27}, {24, 27}, {25, 28}, {24, 28}, {25, 25}, {24, 25},
        //      {25, 26}, {24, 26}, {25, 29}, {24, 29}},
        //     {{26, 25}, {26, 26}, {26, 27}},
        //     "Ambush from All Sides",
        // },
        {
            17,
            13,
            {{29, 20}, {31, 23}, {33, 26}, {32, 20}, {34, 23}, {35, 20},
             {34, 20}, {33, 23}, {33, 20}, {32, 23}, {31, 20}},
            {{35, 21}, {34, 21}, {35, 22}},
            "雙線迎擊",
            {{19, 33}, {20, 33}, {20, 35}},
        },
        {
            21,
            10,
            {{33, 27}, {34, 25}, {34, 30}, {35, 27}, {35, 29}, {35, 24},
             {35, 25}, {34, 27}, {35, 30}, {35, 28}, {34, 26}},
            {{36, 26}, {36, 27}, {34, 28}},
            "庭院圍戰",
            {{28, 26}, {28, 28}, {28, 30}},
        },
        {
            24,
            11,
            {{35, 32}, {35, 28}, {35, 26}, {35, 34}, {35, 36}, {35, 24},
             {35, 35}, {35, 33}, {35, 27}, {35, 25}, {35, 30}},
            {{36, 32}, {36, 31}, {36, 28}},
            "長廊固守",
            {{23, 26}, {23, 30}, {23, 34}},
        },
        {
            26,
            11,
            {{30, 29}, {33, 28}, {32, 33}, {34, 31}, {36, 28}, {36, 35},
             {35, 28}, {34, 28}, {37, 35}, {37, 28}, {33, 32}},
            {{35, 29}, {35, 30}, {35, 31}},
            "側殿突圍",
            {{24, 23}, {25, 24}, {26, 23}},
        },
        {
            54,
            15,
            {{24, 27}, {24, 29}, {24, 25}, {24, 31}, {24, 23}, {24, 33},
             {24, 32}, {24, 30}, {24, 28}, {24, 26}, {24, 24}},
            {{25, 27}, {25, 29}, {25, 31}},
            "長廊夾擊",
            {{14, 26}, {14, 27}, {14, 28}},
        },
        {
            56,
            20,
            {{17, 29}, {18, 29}, {19, 29}, {20, 29}, {21, 29}, {22, 29},
             {23, 29}, {16, 29}, {22, 30}, {22, 28}, {23, 30}},
            {{19, 30}, {20, 30}, {21, 30}},
            "山門死戰",
            {{11, 28}, {12, 28}, {13, 28}},
        },
        {
            60,
            10,
            {{32, 20}, {36, 17}, {35, 20}, {36, 24}, {38, 20}, {41, 20},
             {40, 20}, {39, 20}, {37, 20}, {36, 20}, {36, 22}},
            {{33, 20}, {34, 20}, {36, 21}},
            "散陣遭遇",
            {{17, 22}, {17, 23}, {17, 25}},
        },
        {
            80,
            14,
            {{32, 34}, {32, 31}, {32, 28}, {32, 25}, {32, 22}, {32, 19},
             {32, 33}, {32, 32}, {32, 30}, {32, 29}, {32, 27}},
            {{31, 32}, {31, 31}, {31, 30}},
            "狹道拒守",
            {{20, 32}, {21, 35}, {22, 32}},
        },
        {
            ChessRiversideMap::BattleId,
            static_cast<int>(kRiversideEnemyPositions.size()),
            // Alternate the bridge and ford approach slots before filling the central reserve.
            {{37, 27}, {36, 37}, {37, 29}, {37, 39}, {39, 26}, {39, 36},
             {39, 29}, {39, 39}, {40, 30}, {40, 33}, {41, 35}},
            {{40, 27}, {42, 32}, {41, 38}},
            "蘆灣雙渡",
            {{21, 27}, {21, 33}, {20, 40}},
        },
    };
    return maps;
}

const ChessBattleMapCatalogEntry* ChessBattleMapCatalog::find(int battleId)
{
    const auto& maps = entries();
    const auto found = std::ranges::find(maps, battleId, &ChessBattleMapCatalogEntry::battleId);
    return found == maps.end() ? nullptr : &*found;
}

std::vector<int> ChessBattleMapCatalog::fittingMapIds(
    const ChessGameContent& content,
    int allyCount,
    int enemyCount)
{
    std::vector<int> result;
    for (const auto& map : entries())
    {
        const auto found = content.battleMaps().find(map.battleId);
        if (found != content.battleMaps().end()
            && static_cast<int>(map.teammatePositions.size()) >= allyCount
            && map.enemyCapacity >= enemyCount
            && static_cast<int>(std::min(found->second.enemyX.size(), found->second.enemyY.size())) >= enemyCount)
            result.push_back(map.battleId);
    }
    return result;
}

std::string_view ChessBattleMapCatalog::displayName(int battleId)
{
    if (battleId == ChessPvpMapLayout::BattleId)
    {
        return ChessPvpMapLayout::DisplayName;
    }
    const auto* map = find(battleId);
    return map ? map->name : std::string_view{};
}

}  // namespace KysChess
