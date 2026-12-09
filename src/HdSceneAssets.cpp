#include "HdSceneAssets.h"

#include <cassert>
#include <charconv>
#include <format>

namespace KysChess
{

namespace
{

constexpr std::uint64_t kFnvOffsetBasis = 14695981039346656037ULL;
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

std::uint64_t hashInt16Span(std::uint64_t hash, std::span<const std::int16_t> values)
{
    for (const std::int16_t value : values)
    {
        const auto bits = static_cast<std::uint16_t>(value);
        hash ^= static_cast<std::uint8_t>(bits & 0xFFu);
        hash *= kFnvPrime;
        hash ^= static_cast<std::uint8_t>((bits >> 8) & 0xFFu);
        hash *= kFnvPrime;
    }
    return hash;
}

std::string_view trimAscii(std::string_view text)
{
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '\r' || text.front() == '\n'))
    {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r' || text.back() == '\n'))
    {
        text.remove_suffix(1);
    }
    return text;
}

}    // namespace

bool hasHdBattlefield(int battlefieldId)
{
    return battlefieldId == 23;
}

bool hasHdSubMap(int submapId)
{
    return submapId == 53;
}

bool supportsFullMapHdCanvas(int maxTextureSize, bool legacyBrowser)
{
    if (legacyBrowser)
    {
        return false;
    }
    return maxTextureSize <= 0
        || (maxTextureSize >= kFullMapHdCanvasWidth && maxTextureSize >= kFullMapHdCanvasHeight);
}

std::uint64_t computeLayerFingerprint(std::span<const std::int16_t> values)
{
    return hashInt16Span(kFnvOffsetBasis, values);
}

std::uint64_t computeBattlefieldLayerFingerprint(std::span<const std::int16_t> layers)
{
    assert(layers.size() == 2u * 64u * 64u);
    return computeLayerFingerprint(layers);
}

std::uint64_t computeSubMapLayerFingerprint(
    std::span<const std::int16_t> earth,
    std::span<const std::int16_t> building,
    std::span<const std::int16_t> decoration,
    std::span<const std::int16_t> buildingHeight,
    std::span<const std::int16_t> decorationHeight)
{
    constexpr std::size_t kLayerCells = 64u * 64u;
    assert(earth.size() == kLayerCells);
    assert(building.size() == kLayerCells);
    assert(decoration.size() == kLayerCells);
    assert(buildingHeight.size() == kLayerCells);
    assert(decorationHeight.size() == kLayerCells);
    std::uint64_t hash = kFnvOffsetBasis;
    hash = hashInt16Span(hash, earth);
    hash = hashInt16Span(hash, building);
    hash = hashInt16Span(hash, decoration);
    hash = hashInt16Span(hash, buildingHeight);
    hash = hashInt16Span(hash, decorationHeight);
    return hash;
}

std::string formatLayerFingerprint(std::uint64_t fingerprint)
{
    return std::format("{:016x}", fingerprint);
}

bool matchesFingerprintManifest(std::string_view manifestText, int sceneId, std::uint64_t expectedFingerprint)
{
    if (manifestText.empty())
    {
        return false;
    }
    const std::string expectedHex = formatLayerFingerprint(expectedFingerprint);
    std::size_t pos = 0;
    while (pos < manifestText.size())
    {
        const std::size_t newline = manifestText.find('\n', pos);
        const std::size_t end = newline == std::string_view::npos ? manifestText.size() : newline;
        const std::string_view line = trimAscii(manifestText.substr(pos, end - pos));
        pos = newline == std::string_view::npos ? manifestText.size() : newline + 1;
        if (line.empty() || line.starts_with('#'))
        {
            continue;
        }
        const std::size_t colon = line.find(':');
        if (colon == std::string_view::npos)
        {
            if (line == expectedHex)
            {
                return true;
            }
            continue;
        }
        const std::string_view idPart = trimAscii(line.substr(0, colon));
        const std::string_view hexPart = trimAscii(line.substr(colon + 1));
        int parsedId{};
        const auto [ptr, ec] = std::from_chars(idPart.data(), idPart.data() + idPart.size(), parsedId);
        if (ec == std::errc{} && ptr == idPart.data() + idPart.size() && parsedId == sceneId)
        {
            return hexPart == expectedHex;
        }
    }
    return false;
}

}    // namespace KysChess
