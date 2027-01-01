#pragma once
#include "dragon/kys_environment.h"
#include "dragon/kys_render_stats.h"

namespace kysppc
{
// MapScroll owns the landscape and the traveller patch. Submit just their
// current crop to KYS-CPP's active SDL target, leaving all UI to the host.
class Presenter
{
public:
    RenderStats stats;
    SDL_Renderer* device = nullptr;
    void mapPage(SDL_Surface* page, SDL_Rect view, SDL_Surface* patch, SDL_Rect source, SDL_Rect destination,
        uint64_t revision, SDL_Color sky, uint64_t patchRevision, const RainLayer* rain, const NightLights* lights,
        SDL_Rect lightView, const CaveLayer* cave);
    bool canStagePage(uint64_t) const { return false; }
    bool pageStaged(uint64_t) const { return false; }
    void stageMapPage(SDL_Surface*, SDL_Rect, uint64_t) {}
    void setBattleContacts(Environment* environment, const EnvironmentOptions& options)
    {
        contacts = environment;
        lighting = options;
    }
    void drawFighter(SpriteDraw& actor, SDL_Color tint, uint8_t alpha);
    // A continuously moving battle camera may lie between two cell centers.
    SDL_FRect output{};
private:
    SurfaceHandle canvas;
    TextureHandle texture, rainTexture, nightTexture;
    bool triedNightBlend = false;
    SDL_Rect previous{};
    uint64_t pageId = 0, actorId = 0;
    std::vector<SDL_Vertex> vertices;
    std::vector<int> indices;
    Environment* contacts = nullptr;
    EnvironmentOptions lighting;
    SurfaceHandle actors;
    TextureHandle overlay;
};
}
