#pragma once

#include <SDL3/SDL.h>

#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

struct TextureWarpper;

class BattleLightingMasks
{
public:
    struct Region
    {
        SDL_Texture* texture;
        SDL_Point origin;
    };

    static bool useAtlas(SDL_Renderer* renderer);
    void prepare(SDL_Renderer* renderer, std::span<TextureWarpper* const> sprites);
    void uploadNext();
    std::size_t completed() const { return completed_; }
    std::size_t total() const { return total_; }
    bool hasRegions() const { return !regions_.empty(); }
    const Region* find(const TextureWarpper& sprite) const;

private:
    using TexturePtr = std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>;
    struct Slot
    {
        TextureWarpper* sprite;
        SDL_Rect rect;
        SDL_Point sourceOrigin;
        bool ready{};
    };
    struct Page
    {
        int width{};
        int height{};
        std::vector<Slot> slots;
        TexturePtr texture{nullptr, SDL_DestroyTexture};
    };
    struct SeparateMask
    {
        TextureWarpper* sprite;
        TexturePtr texture{nullptr, SDL_DestroyTexture};
    };

    SDL_Renderer* renderer_{};
    int pageSize_{};
    std::unique_ptr<SDL_Palette, decltype(&SDL_DestroyPalette)> palette_{nullptr, SDL_DestroyPalette};
    std::vector<Page> pages_;
    std::vector<SeparateMask> separate_;
    std::unordered_map<const TextureWarpper*, Region> regions_;
    std::vector<Uint8> pagePixels_;
    std::size_t nextPage_{};
    std::size_t nextSlot_{};
    std::size_t nextSeparate_{};
    std::size_t completed_{};
    std::size_t total_{};

    void uploadPage(Page& page);
};
