#pragma once
#include <format>
#include <optional>
#include <string>

struct SaveSlot
{
    std::string directory;
    int number;
    bool zipped = false;

    std::string archive() const { return std::format("{}/{}.zip", directory, number); }
    std::string database() const { return std::format("{}/{}.db", directory, number); }
    std::string layers() const { return number ? std::format("{}/s{}.grp", directory, number) : directory + "/allsin.grp"; }
    std::string events() const { return number ? std::format("{}/d{}.grp", directory, number) : directory + "/alldef.grp"; }
    std::string primaryFile() const { return zipped ? archive() : database(); }

    template<class FileTime> bool hasLooseFiles(FileTime modified) const
    {
        return modified(database()) && modified(layers()) && modified(events());
    }
};

template<class FileTime>
std::optional<SaveSlot> findSaveSlot(SaveSlot bundled, const std::string& playerDirectory, bool zipEnabled, FileTime modified)
{
    if (!playerDirectory.empty() && bundled.number > 0 && bundled.number != 99)
    {
        SaveSlot player{playerDirectory, bundled.number};
        auto archive = modified(player.archive());
        auto db = modified(player.database());
        bool loose = db && modified(player.layers()) && modified(player.events());
        if (archive || loose)
        {
            // A rebuilt edition can change the write format while both generations remain on disk.
            player.zipped = archive && (!loose || *archive > *db || (*archive == *db && zipEnabled));
            return player;
        }
    }
    bundled.zipped = zipEnabled && modified(bundled.archive());
    if (bundled.zipped || bundled.hasLooseFiles(modified)) return bundled;
    return {};
}
