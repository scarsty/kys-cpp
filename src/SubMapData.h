#pragma once

#include "Types.h"

#include <expected>
#include <filesystem>
#include <string>
#include <vector>

std::expected<std::vector<SubMapInfo>, std::string> loadSubMapData(const std::filesystem::path& dataRoot);
