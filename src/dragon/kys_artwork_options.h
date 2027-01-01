#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace kysppc
{
struct CombatArtwork
{
    enum class VfxExtras
    {
        Auto,
        Required,
        Disabled
    };
    std::string fighters, vfx;
    VfxExtras extras = VfxExtras::Auto;
    bool noFighters = false, noVfx = false;
    std::string portraits;
    bool parse(int& index, int argc, char** argv);
    void validate(const std::optional<std::string>& base) const;
    static constexpr const char* usage
        = "[--fighters DIRECTORY | --no-fighters] [--vfx DIRECTORY | --no-vfx] [--vfx-extras | --no-vfx-extras] [--portraits DIRECTORY]";
};

enum class Weather
{
    Auto,
    Clear,
    Rain,
    Storm,
    Snow,
    Mist,
    Dust
};
enum class Sunlight
{
    Golden,
    Day,
    Night,
    Cycle
};

struct Forecast
{
    Weather previous, next;
    int mix;    // Smoothstep weight in 256ths.

    Forecast(Weather w) : previous(w), next(w), mix(256) { }

    Forecast(Weather from, Weather to, int weight) : previous(from), next(to), mix(weight) { }

    int weight(Weather w) const { return (previous == w ? 256 - mix : 0) + (next == w ? mix : 0); }
};

struct EnvironmentOptions
{
    std::string directory;
    Weather weather = Weather::Auto;
    static constexpr Sunlight defaultLight = Sunlight::Cycle;
    Sunlight light = defaultLight;
    bool explicitLight = false;
    bool enabled = true, reflections = true, details = true;
    std::optional<bool> battleLighting;
    std::optional<uint64_t> fixedTime;
    // The scrolling renderer may pause waves and particles while its
    // map is hidden. Sun position still follows the presentation clock.
    std::optional<uint64_t> motionTime;
    // Keep lamp and rain batches on the presenter even at a fixed capture time.
    bool gpuLayers = false;
    // Frozen on the resident page so small crops never resample the biome.
    std::optional<Forecast> pageForecast;
    bool parse(int& index, int argc, char** argv);
    void discover(const std::string& mod, bool hasBase);

    bool battles() const { return !directory.empty() && battleLighting.value_or(true); }

    void validate() const;
    static constexpr const char* usage
        = "[--biomes DIRECTORY | --no-biomes] [--weather auto|clear|rain|storm|snow|mist|dust] "
          "[--light golden|day|night|cycle] [--no-reflections] [--no-details] [--battle-biomes | --no-battle-biomes] [--at-ms N]";
};

std::string_view weatherName(Weather weather);
std::string_view sunlightName(Sunlight light);

}    // namespace kysppc
