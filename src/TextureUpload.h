#ifndef KYS_SRC_TEXTURE_UPLOAD_H
#define KYS_SRC_TEXTURE_UPLOAD_H

#include <SDL3/SDL.h>

#include <cstddef>
#include <memory>
#include <span>
#include <string>
#include <vector>

struct SpriteShadowFootprint
{
    SDL_Rect solidBounds{};   // Tight bounding box of solid pixels (alpha >= 96), excluding baked faint ground shadows.
    float refX{};             // Ground baseline reference X in texture pixels.
    float refY{};             // Ground baseline reference Y in texture pixels.
    float slope{};            // Isometric ground baseline slope dy/dx (0 for flat bases/trees, ~±0.5 for diagonal props/stances).
    bool valid = false;
};

struct DecodedSpriteSurface
{
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> rgba{nullptr, SDL_DestroySurface};
    SDL_Rect alphaBounds{};
    SDL_Point cropOrigin{}; // Offset in game units of the packed image within the authored frame.
    SpriteShadowFootprint shadowFootprint{};
    std::vector<Uint8> whiteAlpha;
};

struct SpriteRawCandidate
{
    std::string bytes;
    std::string filename;
};

struct SpriteRawSource
{
    std::vector<SpriteRawCandidate> candidates;
    bool trimTransparent{};
    bool fightSprite{};
    bool computeShadowFootprint{};
    bool extractWhiteAlpha{};
    int pixelsPerUnit = 1;
};

// Thread-safe CPU decode: PNG/WebP use stateless direct decoders; other formats fall back to mutex-serialized SDL_image.
DecodedSpriteSurface decodeSpriteFromMemory(std::span<const char> bytes, bool trimTransparent,
    bool computeAlphaBounds, bool extractWhiteAlpha, bool fightSprite = false, bool computeShadowFootprint = false);
DecodedSpriteSurface decodeSpriteFromFile(const std::string& filename, bool trimTransparent,
    bool computeAlphaBounds, bool extractWhiteAlpha, bool fightSprite = false, bool computeShadowFootprint = false);
DecodedSpriteSurface decodeSpriteCandidates(const SpriteRawSource& source);
SpriteShadowFootprint computeSpriteShadowFootprint(const SDL_Surface& surface);

SDL_Palette* whiteAlphaPalette();
bool rendererSupportsNativeIndex8(SDL_Renderer* renderer);

// Upload a borrowed surface in a normalized format while preserving the original color and blend semantics.
SDL_Texture* createNormalizedTextureFromSurface(SDL_Renderer* renderer, SDL_Surface* surface,
    SDL_Rect* alphaBounds = nullptr);
// Create a white-tinted alpha mask texture (INDEX8 if natively supported, else RGBA32), reusing pre-extracted alpha bytes.
SDL_Texture* createWhiteMaskTextureFromAlpha(SDL_Renderer* renderer, int w, int h,
    const Uint8* alphaData, int alphaPitch);
SDL_Texture* createWhiteMaskTextureFromSurface(SDL_Renderer* renderer, SDL_Surface* surface);
void whitenTextureSurface(SDL_Surface* surface);

#endif // KYS_SRC_TEXTURE_UPLOAD_H
