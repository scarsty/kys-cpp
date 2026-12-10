#ifndef KYS_SRC_GAME_VERSION_H
#define KYS_SRC_GAME_VERSION_H

#include <filesystem>
#include <string>
#include <string_view>

namespace KysChess
{

std::string loadGameVersion(const std::filesystem::path& dataRoot);
bool chessGameVersionsCompatible(std::string_view savedVersion, std::string_view currentVersion);

}

#endif // KYS_SRC_GAME_VERSION_H
