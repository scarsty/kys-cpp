#ifndef KYS_SRC_SAVE_H
#define KYS_SRC_SAVE_H

#include "Types.h"
#include <array>
#include <set>
#include <string>
#include <vector>

class Save
{
public:
    static constexpr int AutoSlot = 4;

    int InSubMap{}, MainMapX{}, MainMapY{}, SubMapX{}, SubMapY{}, FaceTowards{};
    std::array<int, TEAMMATE_COUNT> Team{};

    bool load(int num);
    bool save(int num);
    bool exportSlotJson(int num, std::string& payload);
    bool importSlotJson(int num, const std::string& payload);
    bool prepareChessMode();

    const std::set<int>& chessFavorites() const { return chessFavorites_; }
    bool toggleChessFavorite(int roleId);
    void clearChessFavorites() { chessFavorites_.clear(); }

    static Save* getInstance()
    {
        static Save s;
        return &s;
    }

    std::string getFilename(int slot);
    bool checkSaveFileExist(int num);

    SubMapInfo* getSubMapInfo(int id)
    {
        if (id < 0 || id >= submaps_.size())
        {
            return nullptr;
        }
        return &submaps_[id];
    }

    const std::vector<SubMapInfo>& getSubMapInfos() const { return submaps_; }

private:
    std::set<int> chessFavorites_;
    std::vector<SubMapInfo> submaps_;
    bool loadSharedGameData();
};

#endif // KYS_SRC_SAVE_H
