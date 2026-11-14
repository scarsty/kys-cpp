#include "SubMapData.h"

#include "GrpIdxFile.h"
#include "SQLite3Wrapper.h"
#include "Utf8Path.h"

#include <cstring>

std::expected<std::vector<SubMapInfo>, std::string> loadSubMapData(const std::filesystem::path& dataRoot)
{
    const auto databasePath = dataRoot / "save" / "game.db";
    if (!std::filesystem::is_regular_file(databasePath))
    {
        return std::unexpected("找不到場景資料庫");
    }
    SQLite3Wrapper database;
    if (!database.open(KysChess::pathToUtf8(databasePath)))
    {
        return std::unexpected(database.getErrorMessage());
    }
    auto records = database.query("select * from submap order by 1");
    if (!records.isValid() || records.getColumnCount() != 22)
    {
        return std::unexpected("場景資料表格式無效");
    }

    std::vector<SubMapInfo> maps;
    while (records.step())
    {
        auto& map = maps.emplace_back();
        map.ID = records.getColumnInt(0);
        if (map.ID != static_cast<int>(maps.size()) - 1)
        {
            return std::unexpected("場景編號必須由零開始連續排列");
        }
        map.Name = records.getColumnText(1);
        map.ExitMusic = records.getColumnInt(2);
        map.EntranceMusic = records.getColumnInt(3);
        map.JumpSubMap = records.getColumnInt(4);
        map.EntranceCondition = records.getColumnInt(5);
        map.MainEntranceX1 = records.getColumnInt(6);
        map.MainEntranceY1 = records.getColumnInt(7);
        map.MainEntranceX2 = records.getColumnInt(8);
        map.MainEntranceY2 = records.getColumnInt(9);
        map.EntranceX = records.getColumnInt(10);
        map.EntranceY = records.getColumnInt(11);
        for (int index = 0; index < 3; ++index)
        {
            map.ExitX[index] = records.getColumnInt(12 + index);
            map.ExitY[index] = records.getColumnInt(15 + index);
        }
        map.JumpX = records.getColumnInt(18);
        map.JumpY = records.getColumnInt(19);
        map.JumpReturnX = records.getColumnInt(20);
        map.JumpReturnY = records.getColumnInt(21);
    }
    if (maps.empty())
    {
        return std::unexpected("場景資料表沒有記錄");
    }

    static_assert(sizeof(SubMapEvent) == 11 * sizeof(MAP_INT));
    constexpr int layerBytes = sizeof(MAP_INT) * SUBMAP_LAYER_COUNT * SUBMAP_COORD_COUNT * SUBMAP_COORD_COUNT;
    constexpr int eventBytes = sizeof(SubMapEvent) * SUBMAP_EVENT_COUNT;
    const int layerTotal = static_cast<int>(maps.size()) * layerBytes;
    const int eventTotal = static_cast<int>(maps.size()) * eventBytes;
    std::vector<char> layers(layerTotal);
    std::vector<char> events(eventTotal);
    if (GrpIdxFile::readFile(KysChess::pathToUtf8(dataRoot / "save" / "allsin.grp"), layers.data(), layerTotal) != layerTotal
        || GrpIdxFile::readFile(KysChess::pathToUtf8(dataRoot / "save" / "alldef.grp"), events.data(), eventTotal) != eventTotal)
    {
        return std::unexpected("場景圖層或事件圖像資料不完整");
    }
    for (std::size_t index = 0; index < maps.size(); ++index)
    {
        std::memcpy(&maps[index].LayerData(0, 0, 0), layers.data() + index * layerBytes, layerBytes);
        std::memcpy(maps[index].Event(0), events.data() + index * eventBytes, eventBytes);
    }
    return maps;
}
