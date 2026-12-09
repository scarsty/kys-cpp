#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace KysChess
{

// Scenes that ship default (required) HD classic/paper asset packs.
bool hasHdBattlefield(int battlefieldId);
bool hasHdSubMap(int submapId);

// Deterministic 64-bit FNV-1a fingerprint over little-endian int16 map layers.
std::uint64_t computeLayerFingerprint(std::span<const std::int16_t> values);
std::uint64_t computeBattlefieldLayerFingerprint(std::span<const std::int16_t> layers);
std::uint64_t computeSubMapLayerFingerprint(
    std::span<const std::int16_t> earth,
    std::span<const std::int16_t> building,
    std::span<const std::int16_t> decoration,
    std::span<const std::int16_t> buildingHeight,
    std::span<const std::int16_t> decorationHeight);

std::string formatLayerFingerprint(std::uint64_t fingerprint);
bool matchesFingerprintManifest(std::string_view manifestText, int sceneId, std::uint64_t expectedFingerprint);

}    // namespace KysChess
