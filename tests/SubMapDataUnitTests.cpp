#include "SubMapData.h"
#include "SQLite3Wrapper.h"
#include "Utf8Path.h"

#include <catch2/catch_test_macros.hpp>
#include <zip.h>

#include <chrono>
#include <fstream>
#include <format>

namespace
{
class SceneFiles
{
public:
    SceneFiles()
        : root(std::filesystem::temp_directory_path() / std::format(
              "kys-submap-test-{}", std::chrono::steady_clock::now().time_since_epoch().count()))
    {
        std::filesystem::create_directories(root / "save");
    }

    ~SceneFiles() { std::filesystem::remove_all(root); }

    void database(int mapCount = 2)
    {
        SQLite3Wrapper db;
        REQUIRE(db.open(KysChess::pathToUtf8(root / "save/game.db")));
        std::string columns;
        for (int index = 0; index < 22; ++index)
        {
            columns += std::format("{}c{} {}", index ? "," : "", index, index == 1 ? "text" : "integer");
        }
        REQUIRE(db.execute("create table submap(" + columns + ")"));
        // 反向寫入，驗證讀取順序依場景編號排列。
        for (int id = mapCount - 1; id >= 0; --id)
        {
            std::string values = std::format("{},'場景{}'", id, id);
            for (int index = 2; index < 22; ++index)
            {
                values += std::format(",{}", id * 100 + index);
            }
            REQUIRE(db.execute("insert into submap values(" + values + ")"));
        }
    }

    void archive(const std::string& name, const std::vector<MAP_INT>& data, bool zipped)
    {
        const auto filename = root / "save" / name;
        const auto bytes = data.size() * sizeof(MAP_INT);
        if (zipped)
        {
            auto* zip = zip_open(KysChess::pathToUtf8(filename).append(".zip").c_str(), ZIP_CREATE | ZIP_TRUNCATE, nullptr);
            REQUIRE(zip);
            auto* source = zip_source_buffer(zip, data.data(), bytes, 0);
            REQUIRE(source);
            REQUIRE(zip_file_add(zip, name.c_str(), source, ZIP_FL_OVERWRITE) >= 0);
            REQUIRE(zip_close(zip) == 0);
        }
        else
        {
            std::ofstream file(filename, std::ios::binary);
            file.write(reinterpret_cast<const char*>(data.data()), bytes);
            REQUIRE(file.good());
        }
    }

    void archives(bool zipped)
    {
        constexpr int layerSize = SUBMAP_COORD_COUNT * SUBMAP_COORD_COUNT;
        std::vector<MAP_INT> layers(2 * SUBMAP_LAYER_COUNT * layerSize);
        for (int map = 0; map < 2; ++map)
        {
            for (int layer = 0; layer < SUBMAP_LAYER_COUNT; ++layer)
            {
                layers[(map * SUBMAP_LAYER_COUNT + layer) * layerSize + 17 + 23 * SUBMAP_COORD_COUNT] = map * 100 + layer;
            }
        }
        archive("allsin.grp", layers, zipped);
        std::vector<MAP_INT> events(2 * SUBMAP_EVENT_COUNT * 11);
        for (int map = 0; map < 2; ++map)
        {
            for (int field = 0; field < 11; ++field)
            {
                events[(map * SUBMAP_EVENT_COUNT + 7) * 11 + field] = map * 100 + field;
            }
        }
        archive("alldef.grp", events, zipped);
    }

    std::filesystem::path root;
};
}

TEST_CASE("scene reader preserves database fields and binary archive offsets", "[scene][data]")
{
    SceneFiles files;
    files.database();
    bool zipped{};
    SECTION("raw archives") { zipped = false; }
    SECTION("ZIP archives") { zipped = true; }
    files.archives(zipped);

    auto loaded = loadSubMapData(files.root);
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->size() == 2);
    for (int id = 0; id < 2; ++id)
    {
        auto& map = loaded->at(id);
        CHECK(map.ID == id);
        CHECK(map.Name == std::format("場景{}", id));
        CHECK(map.ExitMusic == id * 100 + 2);
        CHECK(map.EntranceMusic == id * 100 + 3);
        CHECK(map.JumpSubMap == id * 100 + 4);
        CHECK(map.EntranceCondition == id * 100 + 5);
        CHECK(map.MainEntranceX1 == id * 100 + 6);
        CHECK(map.MainEntranceY1 == id * 100 + 7);
        CHECK(map.MainEntranceX2 == id * 100 + 8);
        CHECK(map.MainEntranceY2 == id * 100 + 9);
        CHECK(map.EntranceX == id * 100 + 10);
        CHECK(map.EntranceY == id * 100 + 11);
        for (int index = 0; index < 3; ++index)
        {
            CHECK(map.ExitX[index] == id * 100 + 12 + index);
            CHECK(map.ExitY[index] == id * 100 + 15 + index);
        }
        CHECK(map.JumpX == id * 100 + 18);
        CHECK(map.JumpY == id * 100 + 19);
        CHECK(map.JumpReturnX == id * 100 + 20);
        CHECK(map.JumpReturnY == id * 100 + 21);
        for (int layer = 0; layer < SUBMAP_LAYER_COUNT; ++layer)
        {
            CHECK(map.LayerData(layer, 17, 23) == id * 100 + layer);
        }
        const auto* event = map.Event(7);
        CHECK(event->CannotWalk == id * 100);
        CHECK(event->Event1 == id * 100 + 2);
        CHECK(event->CurrentPic == id * 100 + 5);
        CHECK(event->X() == id * 100 + 9);
        CHECK(event->Y() == id * 100 + 10);
    }
}

TEST_CASE("scene reader rejects missing and incomplete data", "[scene][data]")
{
    SceneFiles files;
    SECTION("missing database")
    {
        CHECK_FALSE(loadSubMapData(files.root));
        CHECK_FALSE(std::filesystem::exists(files.root / "save/game.db"));
    }
    SECTION("empty scene table")
    {
        files.database(0);
        CHECK_FALSE(loadSubMapData(files.root));
    }
    SECTION("missing archives")
    {
        files.database();
        CHECK_FALSE(loadSubMapData(files.root));
    }
    SECTION("truncated archive")
    {
        files.database();
        files.archives(true);
        files.archive("alldef.grp", {1, 2, 3}, true);
        CHECK_FALSE(loadSubMapData(files.root));
    }
    SECTION("noncontiguous scene IDs")
    {
        files.database();
        SQLite3Wrapper db(KysChess::pathToUtf8(files.root / "save/game.db"));
        REQUIRE(db.execute("update submap set c0 = 3 where c0 = 1"));
        CHECK_FALSE(loadSubMapData(files.root));
    }
}
