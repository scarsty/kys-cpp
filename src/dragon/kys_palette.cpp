#include "kys_palette.h"

#include <algorithm>
#include <cstddef>
#include <span>

namespace kysppc
{
void PaletteAnimation::write(int offset, uint16_t word)
{
    // Scripts address bytes, including unaligned little-endian words. A write
    // starting at the last channel has just one byte inside the palette.
    if (offset < 0 || size_t(offset) >= sizeof(DosPalette)) return;
    for (auto* colors : { &original_, &lit_, &current_ })
    {
        auto bytes = std::as_writable_bytes(std::span{ *colors });
        bytes[offset] = std::byte(word & 0xff);
        if (size_t(offset + 1) < bytes.size()) bytes[offset + 1] = std::byte(word >> 8);
    }
}

void PaletteAnimation::advance(uint64_t ticks, bool nightEffect)
{
    if (nightEffect)
    {
        constexpr double minutesPerFrame = 0.3;
        minutes += minutesPerFrame;
        if (minutes > minutesPerDay) minutes = 0;
        const double day = minutes / minutesPerDay;
        const double light = std::min(day, 1.0 - day);
        // The original night tint reduces blue less than red and green.
        const double warm = 0.6 + light;
        const double blue = 1.0 - 0.4 / 1.3 + light / 1.3;
        const auto tint = [](uint8_t channel, double factor)
        {
            return uint8_t(std::min(int(channel * factor), DosColor::maxChannel));
        };
        std::ranges::transform(original_, lit_.begin(),
            [&](DosColor color)
            {
                return DosColor{ tint(color.r, warm), tint(color.g, warm), tint(color.b, blue) };
            });
    }
    else
        lit_ = original_;
    current_ = lit_;

    // The two DOS bands cycle independently, always relative to the lit palette.
    constexpr struct Band
    {
        int first, count;
    } bands[]{ { 0xe0, 8 }, { 0xf4, 9 } };

    for (const auto [first, count] : bands)
    {
        auto begin = current_.begin() + first;
        const int shift = int(ticks / frameMs % count);
        std::rotate(begin, begin + count - shift, begin + count);
    }
}
}    // namespace kysppc
