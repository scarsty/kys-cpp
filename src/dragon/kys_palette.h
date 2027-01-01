#pragma once
#include <array>
#include <cstdint>

namespace kysppc
{
// The classic .col file is a sequence of six-bit RGB triples, indexed by a byte.
struct DosColor
{
    static constexpr int maxChannel = 63;
    static constexpr int scale = 4;

    uint8_t r, g, b;
    bool operator==(const DosColor&) const = default;
};

inline constexpr int paletteColorCount = 256;
using DosPalette = std::array<DosColor, paletteColorCount>;
static_assert(sizeof(DosPalette) == 768);

class PaletteAnimation
{
public:
    static constexpr int frameMs = 200;
    static constexpr int minutesPerDay = 24 * 60;

    void reset(const DosPalette& colors) { original_ = lit_ = current_ = colors; }

    void write(int offset, uint16_t word);
    void advance(uint64_t ticks, bool nightEffect);

    // Portraits and the overview use daylight without the animated color bands.
    const DosPalette& lit() const { return lit_; }

    const DosPalette& current() const { return current_; }

    double minutes = 0;

private:
    DosPalette original_{ }, lit_{ }, current_{ };
};
}    // namespace kysppc
