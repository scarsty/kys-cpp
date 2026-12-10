#ifndef KYS_SRC_SUB_MAP_DATA_H
#define KYS_SRC_SUB_MAP_DATA_H

#include "Types.h"

#include <expected>
#include <filesystem>
#include <string>
#include <vector>

std::expected<std::vector<SubMapInfo>, std::string> loadSubMapData(const std::filesystem::path& dataRoot);

#endif // KYS_SRC_SUB_MAP_DATA_H
