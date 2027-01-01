#pragma once
#include <SDL3/SDL.h>
#include <string>
#include <string_view>

namespace kysppc
{
// An SDL software renderer can use textures, and a hardware renderer can
// still upload a software frame. Keep the driver and composition separate.
struct RenderStats
{
    std::string_view driver = "none", path = "cpu", fallback, localFallback;
    uint64_t rasterNs{ }, uploadBytes{ }, readbackBytes{ };
    unsigned uploads{ }, scratchSprites{ }, quads{ }, batches{ };

    bool hardware() const { return driver != "none" && driver != SDL_SOFTWARE_RENDERER; }

    void begin(SDL_Renderer* renderer);
    void uploaded(int w, int h);
    bool update(SDL_Texture* texture, const SDL_Rect* area, const void* pixels, int pitch);
    SDL_Texture* textureFrom(SDL_Renderer* renderer, SDL_Surface* image);
    void add(const RenderStats& frame);
    std::string json(unsigned frames = 1) const;
};

// Elapsed time in CPU pixel passes, including parallel bands. Never include
// encoding, GPU readback or a worker's idle time between slices.
struct RasterTimer
{
    uint64_t& total;
    bool enabled = true;
    uint64_t start = enabled ? SDL_GetTicksNS() : 0;

    ~RasterTimer()
    {
        if (enabled) total += SDL_GetTicksNS() - start;
    }
};
}
