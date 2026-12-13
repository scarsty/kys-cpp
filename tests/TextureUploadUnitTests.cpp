#include "SpriteAtlas.h"
#include "TextureManager.h"
#include "TextureUpload.h"

#include <catch2/catch_test_macros.hpp>
#include <array>
#include <cstdlib>
#include <future>
#include <memory>
#include <vector>

TEST_CASE("Fight sprite density keeps atlas sampling separate from anchored layout", "[texture]")
{
    TextureWarpper fighter;
    fighter.pixelsPerUnit = 2;
    fighter.tex_rect[0] = {331, 47, 120, 220};
    fighter.tex_white_rect = {50, 204, 120, 220};
    const auto frame = fighter.logicalBounds({0, 0, 120, 220});
    CHECK(frame.w == 60);
    CHECK(frame.h == 110);
    const auto bounds = fighter.logicalBounds({5, 3, 114, 206});
    CHECK(bounds.x == 2);
    CHECK(bounds.y == 1);
    CHECK(bounds.w == 58);
    CHECK(bounds.h == 104);
    const auto crop = fighter.sourceCrop(bounds);
    CHECK(crop.x == 335);
    CHECK(crop.y == 49);
    CHECK(crop.w == 116);
    CHECK(crop.h == 208);
    CHECK(fighter.whiteSourceRect().h == 220);

    TextureWarpper original;
    original.tex_rect[0] = {21, 36, 60, 110};
    const auto unscaled = original.sourceCrop(original.logicalBounds({2, 1, 58, 104}));
    CHECK(unscaled.x == 23);
    CHECK(unscaled.y == 37);
    CHECK(unscaled.w == 58);
    CHECK(unscaled.h == 104);
}

namespace
{
using SurfacePtr = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
using TexturePtr = std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>;

struct UploadFixture
{
    SurfacePtr output{SDL_CreateSurface(4, 1, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface};
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer{
        SDL_CreateSoftwareRenderer(output.get()), SDL_DestroyRenderer};

    UploadFixture()
    {
        REQUIRE(output);
        REQUIRE(renderer);
    }

    std::vector<Uint8> draw(SDL_Texture* texture, SDL_PixelFormat targetFormat, int copies)
    {
        std::vector<TexturePtr> targets;
        for (int i = 0; i < copies; ++i)
        {
            targets.emplace_back(SDL_CreateTexture(renderer.get(), targetFormat,
                SDL_TEXTUREACCESS_TARGET, 4, 1), SDL_DestroyTexture);
            REQUIRE(targets.back());
            REQUIRE(SDL_SetRenderTarget(renderer.get(), targets.back().get()));
            REQUIRE(SDL_SetRenderDrawColor(renderer.get(), 13, 27, 41, 59));
            REQUIRE(SDL_RenderClear(renderer.get()));
            REQUIRE(SDL_RenderTexture(renderer.get(), texture, nullptr, nullptr));
            texture = targets.back().get();
        }
        REQUIRE(SDL_SetRenderTarget(renderer.get(), nullptr));
        REQUIRE(SDL_SetRenderDrawColor(renderer.get(), 83, 61, 37, 101));
        REQUIRE(SDL_RenderClear(renderer.get()));
        REQUIRE(SDL_RenderTexture(renderer.get(), texture, nullptr, nullptr));
        SurfacePtr pixels{SDL_RenderReadPixels(renderer.get(), nullptr), SDL_DestroySurface};
        REQUIRE(pixels);
        std::vector<Uint8> result;
        for (int x = 0; x < 4; ++x)
        {
            Uint8 r{}, g{}, b{}, a{};
            REQUIRE(SDL_ReadSurfacePixel(pixels.get(), x, 0, &r, &g, &b, &a));
            result.insert(result.end(), {r, g, b, a});
        }
        return result;
    }
};

struct SurfaceState
{
    SDL_PixelFormat format{};
    SDL_Colorspace colorspace{};
    SDL_BlendMode blend{};
    std::array<Uint8, 4> modulation{};
    bool hasKey{};
    Uint32 key{};
    std::vector<Uint8> pixels;
    bool operator==(const SurfaceState&) const = default;
};

SurfaceState snapshot(SDL_Surface* surface)
{
    SurfaceState state;
    state.format = surface->format;
    state.colorspace = SDL_GetSurfaceColorspace(surface);
    SDL_GetSurfaceBlendMode(surface, &state.blend);
    SDL_GetSurfaceColorMod(surface, &state.modulation[0], &state.modulation[1], &state.modulation[2]);
    SDL_GetSurfaceAlphaMod(surface, &state.modulation[3]);
    state.hasKey = SDL_SurfaceHasColorKey(surface);
    if (state.hasKey) SDL_GetSurfaceColorKey(surface, &state.key);
    const auto* begin = static_cast<const Uint8*>(surface->pixels);
    state.pixels.assign(begin, begin + surface->pitch * surface->h);
    return state;
}

void checkUpload(UploadFixture& fixture, SDL_Surface* surface)
{
    const auto before = snapshot(surface);
    TexturePtr reference{SDL_CreateTextureFromSurface(fixture.renderer.get(), surface), SDL_DestroyTexture};
    TexturePtr normalized{createNormalizedTextureFromSurface(fixture.renderer.get(), surface), SDL_DestroyTexture};
    REQUIRE(reference);
    REQUIRE(normalized);
    CHECK(normalized->format == SDL_PIXELFORMAT_RGBA32);
    CHECK(snapshot(surface) == before);
    SDL_BlendMode oldBlend{}, newBlend{};
    SDL_GetTextureBlendMode(reference.get(), &oldBlend);
    SDL_GetTextureBlendMode(normalized.get(), &newBlend);
    CHECK(newBlend == oldBlend);
    std::array<Uint8, 4> oldMod{}, newMod{};
    SDL_GetTextureColorMod(reference.get(), &oldMod[0], &oldMod[1], &oldMod[2]);
    SDL_GetTextureAlphaMod(reference.get(), &oldMod[3]);
    SDL_GetTextureColorMod(normalized.get(), &newMod[0], &newMod[1], &newMod[2]);
    SDL_GetTextureAlphaMod(normalized.get(), &newMod[3]);
    CHECK(newMod == oldMod);
    auto oldProps = SDL_GetTextureProperties(reference.get());
    auto newProps = SDL_GetTextureProperties(normalized.get());
    CHECK(SDL_GetNumberProperty(newProps, SDL_PROP_TEXTURE_COLORSPACE_NUMBER, 0)
        == SDL_GetNumberProperty(oldProps, SDL_PROP_TEXTURE_COLORSPACE_NUMBER, 0));
    CHECK(SDL_GetFloatProperty(newProps, SDL_PROP_TEXTURE_SDR_WHITE_POINT_FLOAT, 0)
        == SDL_GetFloatProperty(oldProps, SDL_PROP_TEXTURE_SDR_WHITE_POINT_FLOAT, 0));
    CHECK(SDL_GetFloatProperty(newProps, SDL_PROP_TEXTURE_HDR_HEADROOM_FLOAT, 0)
        == SDL_GetFloatProperty(oldProps, SDL_PROP_TEXTURE_HDR_HEADROOM_FLOAT, 0));
    for (auto scale : {SDL_SCALEMODE_NEAREST, SDL_SCALEMODE_LINEAR})
    {
        SDL_SetTextureScaleMode(reference.get(), scale);
        SDL_SetTextureScaleMode(normalized.get(), scale);
        for (int copies : {0, 1, 3})
        {
            INFO("target copies: " << copies);
            CHECK(fixture.draw(reference.get(), SDL_PIXELFORMAT_RGBA8888, copies)
                == fixture.draw(normalized.get(), SDL_PIXELFORMAT_RGBA32, copies));
        }
    }
}
}

TEST_CASE("texture normalization preserves pixels and effective upload state", "[render][texture]")
{
    UploadFixture fixture;
    for (auto format : {SDL_PIXELFORMAT_RGB24, SDL_PIXELFORMAT_BGRA32, SDL_PIXELFORMAT_RGBA32})
    for (auto blend : {SDL_BLENDMODE_NONE, SDL_BLENDMODE_BLEND, SDL_BLENDMODE_ADD})
    for (bool keyed : {false, true})
    {
        INFO("format: " << SDL_GetPixelFormatName(format) << " blend: " << blend << " keyed: " << keyed);
        SurfacePtr surface{SDL_CreateSurface(4, 1, format), SDL_DestroySurface};
        REQUIRE(surface);
        for (int x = 0; x < 4; ++x)
            REQUIRE(SDL_WriteSurfacePixel(surface.get(), x, 0, 211 - x * 37, 31 + x * 23, 83, x * 85));
        REQUIRE(SDL_SetSurfaceBlendMode(surface.get(), blend));
        REQUIRE(SDL_SetSurfaceColorMod(surface.get(), 137, 219, 71));
        REQUIRE(SDL_SetSurfaceAlphaMod(surface.get(), 173));
        if (keyed)
            REQUIRE(SDL_SetSurfaceColorKey(surface.get(), true, SDL_MapSurfaceRGBA(surface.get(), 174, 54, 83, 85)));
        checkUpload(fixture, surface.get());
    }
}

TEST_CASE("texture normalization preserves indexed color keys without keying duplicate colors", "[render][texture]")
{
    UploadFixture fixture;
    SurfacePtr surface{SDL_CreateSurface(4, 1, SDL_PIXELFORMAT_INDEX8), SDL_DestroySurface};
    REQUIRE(surface);
    auto* palette = SDL_CreateSurfacePalette(surface.get());
    REQUIRE(palette);
    const SDL_Color colors[]{{200, 30, 70, 255}, {200, 30, 70, 255}, {17, 213, 91, 128}, {0, 0, 0, 0}};
    REQUIRE(SDL_SetPaletteColors(palette, colors, 0, 4));
    auto* pixels = static_cast<Uint8*>(surface->pixels);
    for (int x = 0; x < 4; ++x) pixels[x] = static_cast<Uint8>(x);
    REQUIRE(SDL_SetSurfaceColorKey(surface.get(), true, 0));
    REQUIRE(SDL_SetSurfaceColorMod(surface.get(), 177, 233, 91));
    REQUIRE(SDL_SetSurfaceAlphaMod(surface.get(), 151));
    checkUpload(fixture, surface.get());
    for (int i = 0; i < 4; ++i)
    {
        CHECK(palette->colors[i].r == colors[i].r);
        CHECK(palette->colors[i].g == colors[i].g);
        CHECK(palette->colors[i].b == colors[i].b);
        CHECK(palette->colors[i].a == colors[i].a);
    }
}

TEST_CASE("texture normalization retains source color management", "[render][texture]")
{
    UploadFixture fixture;
    for (auto format : {SDL_PIXELFORMAT_BGRA32, SDL_PIXELFORMAT_RGBA32})
    {
        SurfacePtr surface{SDL_CreateSurface(4, 1, format), SDL_DestroySurface};
        REQUIRE(surface);
        REQUIRE(SDL_SetSurfaceColorspace(surface.get(), SDL_COLORSPACE_SRGB_LINEAR));
        auto props = SDL_GetSurfaceProperties(surface.get());
        REQUIRE(SDL_SetFloatProperty(props, SDL_PROP_SURFACE_SDR_WHITE_POINT_FLOAT, 1.0f));
        REQUIRE(SDL_SetFloatProperty(props, SDL_PROP_SURFACE_HDR_HEADROOM_FLOAT, 2.0f));
        for (int x = 0; x < 4; ++x)
            REQUIRE(SDL_WriteSurfacePixel(surface.get(), x, 0, 32 + x * 48, 64, 128, 255));
        checkUpload(fixture, surface.get());
        CHECK(SDL_GetFloatProperty(props, SDL_PROP_SURFACE_SDR_WHITE_POINT_FLOAT, 0) == 1.0f);
        CHECK(SDL_GetFloatProperty(props, SDL_PROP_SURFACE_HDR_HEADROOM_FLOAT, 0) == 2.0f);
    }
}

TEST_CASE("Texture upload records the bounds of even faint sprite pixels", "[render][texture]")
{
    UploadFixture fixture;
    SurfacePtr pixels{SDL_CreateSurface(6, 7, SDL_PIXELFORMAT_BGRA32), SDL_DestroySurface};
    REQUIRE(pixels);
    REQUIRE(SDL_FillSurfaceRect(pixels.get(), nullptr, SDL_MapSurfaceRGBA(pixels.get(), 250, 250, 250, 0)));
    REQUIRE(SDL_WriteSurfacePixel(pixels.get(), 1, 3, 40, 50, 60, 1));
    REQUIRE(SDL_WriteSurfacePixel(pixels.get(), 4, 2, 40, 50, 60, 255));
    REQUIRE(SDL_WriteSurfacePixel(pixels.get(), 3, 5, 40, 50, 60, 255));
    SDL_Rect bounds{};
    TexturePtr uploaded{createNormalizedTextureFromSurface(fixture.renderer.get(), pixels.get(), &bounds),
        SDL_DestroyTexture};
    REQUIRE(uploaded);
    CHECK(bounds.x == 1);
    CHECK(bounds.y == 2);
    CHECK(bounds.w == 4);
    CHECK(bounds.h == 4);
}

TEST_CASE("White sprite masks retain alpha and leave padded rows intact", "[render][texture]")
{
    for (auto format : {SDL_PIXELFORMAT_RGBA32, SDL_PIXELFORMAT_BGRA32})
    {
        constexpr int pitch = 16;
        std::array<Uint8, pitch * 2> bytes{};
        bytes.fill(0x5a);
        SurfacePtr surface{SDL_CreateSurfaceFrom(3, 2, format, bytes.data(), pitch), SDL_DestroySurface};
        REQUIRE(surface);
        for (int y = 0; y < 2; ++y)
            for (int x = 0; x < 3; ++x)
                REQUIRE(SDL_WriteSurfacePixel(surface.get(), x, y, 12, 34, 56, (y * 3 + x) * 51));

        whitenTextureSurface(surface.get());
        for (int y = 0; y < 2; ++y)
        {
            for (int x = 0; x < 3; ++x)
            {
                Uint8 r, g, b, a;
                REQUIRE(SDL_ReadSurfacePixel(surface.get(), x, y, &r, &g, &b, &a));
                CHECK((std::array{r, g, b, a} == std::array<Uint8, 4>{255, 255, 255, Uint8((y * 3 + x) * 51)}));
            }
            for (int padding = 12; padding < pitch; ++padding) CHECK(bytes[y * pitch + padding] == 0x5a);
        }
    }
}

TEST_CASE("White mask upload preserves alpha and matches whitened RGBA rendering", "[render][texture]")
{
    UploadFixture fixture;
    SurfacePtr surface{SDL_CreateSurface(4, 1, SDL_PIXELFORMAT_BGRA32), SDL_DestroySurface};
    REQUIRE(surface);
    for (int x = 0; x < 4; ++x)
        REQUIRE(SDL_WriteSurfacePixel(surface.get(), x, 0, 20 + x * 40, 80, 150, x * 85));
    const auto before = snapshot(surface.get());

    TexturePtr mask{createWhiteMaskTextureFromSurface(fixture.renderer.get(), surface.get()), SDL_DestroyTexture};
    REQUIRE(mask);
    CHECK(snapshot(surface.get()) == before);

    SurfacePtr whitened{SDL_ConvertSurface(surface.get(), SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface};
    REQUIRE(whitened);
    whitenTextureSurface(whitened.get());
    TexturePtr reference{createNormalizedTextureFromSurface(fixture.renderer.get(), whitened.get()), SDL_DestroyTexture};
    REQUIRE(reference);
    SDL_SetTextureBlendMode(reference.get(), SDL_BLENDMODE_BLEND);

    // SDL's software renderer uses a >> 8 approximation for INDEX8 palette blending in SDL_RenderTexture (at most 1 LSB delta),
    // while geometry additive lighting and normal rendering must match the RGBA32 white mask across all four channels.
    const auto maskBlit = fixture.draw(mask.get(), SDL_PIXELFORMAT_RGBA32, 0);
    const auto refBlit = fixture.draw(reference.get(), SDL_PIXELFORMAT_RGBA32, 0);
    REQUIRE(maskBlit.size() == refBlit.size());
    for (std::size_t i = 0; i < maskBlit.size(); i += 4)
    {
        for (int c = 0; c < 3; ++c)
            CHECK(std::abs(int(maskBlit[i + c]) - int(refBlit[i + c])) <= 1);
    }

    // Geometry additive lighting and normal rendering must match the RGBA32 white mask across all four channels.
    const auto drawGeometry = [&](SDL_Texture* texture, SDL_BlendMode blend) {
        REQUIRE(SDL_SetRenderTarget(fixture.renderer.get(), nullptr));
        REQUIRE(SDL_SetRenderDrawColor(fixture.renderer.get(), 83, 61, 37, 101));
        REQUIRE(SDL_RenderClear(fixture.renderer.get()));
        REQUIRE(SDL_SetTextureBlendMode(texture, blend));
        const SDL_FColor tint{0.8f, 0.5f, 0.25f, 1.0f};
        const SDL_Vertex vertices[4] = {
            {{0, 0}, tint, {0, 0}},
            {{4, 0}, tint, {1, 0}},
            {{4, 1}, tint, {1, 1}},
            {{0, 1}, tint, {0, 1}},
        };
        const int indices[6] = {0, 1, 2, 2, 3, 0};
        REQUIRE(SDL_RenderGeometry(fixture.renderer.get(), texture, vertices, 4, indices, 6));
        SurfacePtr pixels{SDL_RenderReadPixels(fixture.renderer.get(), nullptr), SDL_DestroySurface};
        REQUIRE(pixels);
        std::vector<Uint8> result;
        for (int x = 0; x < 4; ++x)
        {
            Uint8 r{}, g{}, b{}, a{};
            REQUIRE(SDL_ReadSurfacePixel(pixels.get(), x, 0, &r, &g, &b, &a));
            result.insert(result.end(), {r, g, b, a});
        }
        return result;
    };
    CHECK(drawGeometry(mask.get(), SDL_BLENDMODE_BLEND) == drawGeometry(reference.get(), SDL_BLENDMODE_BLEND));
    CHECK(drawGeometry(mask.get(), SDL_BLENDMODE_ADD) == drawGeometry(reference.get(), SDL_BLENDMODE_ADD));
}

TEST_CASE("SpriteAtlas packs RGBA sprites and white masks with transparent gutters and page rollover", "[render][texture][atlas]")
{
    UploadFixture fixture;
    SpriteAtlas atlas(16, 12);

    SurfacePtr red{SDL_CreateSurface(4, 1, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface};
    SurfacePtr blue{SDL_CreateSurface(4, 1, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface};
    REQUIRE(red);
    REQUIRE(blue);
    for (int x = 0; x < 4; ++x)
    {
        REQUIRE(SDL_WriteSurfacePixel(red.get(), x, 0, 220, 40, 20, 255));
        REQUIRE(SDL_WriteSurfacePixel(blue.get(), x, 0, 20, 80, 230, 255));
    }

    const auto regionA = atlas.packRgba(fixture.renderer.get(), *red);
    const auto regionB = atlas.packRgba(fixture.renderer.get(), *blue);
    REQUIRE(regionA.packed);
    REQUIRE(regionB.packed);
    CHECK(regionA.texture == regionB.texture);
    CHECK(regionA.rect.x == SpriteAtlas::Padding);
    CHECK(regionA.rect.y == SpriteAtlas::Padding);
    CHECK(regionB.rect.x >= regionA.rect.x + regionA.rect.w + SpriteAtlas::Padding * 2);
    CHECK(atlas.colorPageCount() == 1);

    const auto linearA = atlas.packRgba(fixture.renderer.get(), *red, {}, {}, false, SDL_SCALEMODE_LINEAR);
    const auto linearB = atlas.packRgba(fixture.renderer.get(), *blue, {}, {}, false, SDL_SCALEMODE_LINEAR);
    REQUIRE(linearA.packed);
    REQUIRE(linearB.packed);
    CHECK(linearA.texture == linearB.texture);
    CHECK(linearA.texture != regionA.texture);
    SDL_ScaleMode filter{};
    REQUIRE(SDL_GetTextureScaleMode(linearA.texture, &filter));
    CHECK(filter == SDL_SCALEMODE_LINEAR);

    // Adjacent packed subregions must preserve exact source colors, and 1 px extruded borders (including corners) must not bleed transparency.
    REQUIRE(SDL_SetRenderTarget(fixture.renderer.get(), nullptr));
    REQUIRE(SDL_SetRenderDrawColor(fixture.renderer.get(), 0, 0, 0, 0));
    REQUIRE(SDL_RenderClear(fixture.renderer.get()));
    SDL_FRect srcA{float(regionA.rect.x), float(regionA.rect.y), float(regionA.rect.w), float(regionA.rect.h)};
    REQUIRE(SDL_RenderTexture(fixture.renderer.get(), regionA.texture, &srcA, nullptr));
    SurfacePtr pixels{SDL_RenderReadPixels(fixture.renderer.get(), nullptr), SDL_DestroySurface};
    REQUIRE(pixels);
    for (int x = 0; x < 4; ++x)
    {
        Uint8 r{}, g{}, b{}, a{};
        REQUIRE(SDL_ReadSurfacePixel(pixels.get(), x, 0, &r, &g, &b, &a));
        CHECK((std::array{r, g, b, a} == std::array<Uint8, 4>{220, 40, 20, 255}));
    }

    // Sampling the extruded corner gutter (x-1, y-1) must return the opaque edge color rather than transparent black.
    SDL_FRect gutterSample{float(regionA.rect.x - 1), float(regionA.rect.y - 1), 1.0f, 1.0f};
    SDL_FRect singlePixel{0, 0, 1, 1};
    REQUIRE(SDL_RenderClear(fixture.renderer.get()));
    REQUIRE(SDL_RenderTexture(fixture.renderer.get(), regionA.texture, &gutterSample, &singlePixel));
    SurfacePtr cornerPixels{SDL_RenderReadPixels(fixture.renderer.get(), nullptr), SDL_DestroySurface};
    REQUIRE(cornerPixels);
    Uint8 cr{}, cg{}, cb{}, ca{};
    REQUIRE(SDL_ReadSurfacePixel(cornerPixels.get(), 0, 0, &cr, &cg, &cb, &ca));
    CHECK((std::array{cr, cg, cb, ca} == std::array<Uint8, 4>{220, 40, 20, 255}));

    // Batched upload mode must flush all staged sprites on batch end, including partial-width single-copy bands and shelf backfills across batches.
    {
        SpriteAtlas batchedAtlas(64, 32);
        SurfacePtr green{SDL_CreateSurface(4, 1, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface};
        SurfacePtr tallYellow{SDL_CreateSurface(4, 24, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface};
        REQUIRE(green);
        REQUIRE(tallYellow);
        for (int x = 0; x < 4; ++x)
        {
            REQUIRE(SDL_WriteSurfacePixel(green.get(), x, 0, 30, 210, 60, 255));
            for (int y = 0; y < 24; ++y)
            {
                const Uint8 r = y == 23 ? 180 : 240;
                const Uint8 g = y == 23 ? 90 : 220;
                const Uint8 b = y == 23 ? 250 : 40;
                REQUIRE(SDL_WriteSurfacePixel(tallYellow.get(), x, y, r, g, b, 255));
            }
        }
        SpriteAtlasRegion bA{}, bB{}, bC{}, bD{};
        {
            // First batch: occupy only part of the page width (bandMaxX < pageWidth) to test full-page-pitch single-copy upload.
            SpriteAtlas::ScopedBatch batch(batchedAtlas);
            bA = batchedAtlas.packRgba(fixture.renderer.get(), *red);
            bB = batchedAtlas.packRgba(fixture.renderer.get(), *blue);
            REQUIRE(bA.packed);
            REQUIRE(bB.packed);
        }
        {
            // Second batch: backfill the first shelf (dirtyStartX > 0) and open a new shelf (dirtyStartX == 0) in the same batch.
            SpriteAtlas::ScopedBatch batch(batchedAtlas);
            bC = batchedAtlas.packRgba(fixture.renderer.get(), *green);
            bD = batchedAtlas.packRgba(fixture.renderer.get(), *tallYellow);
            REQUIRE(bC.packed);
            REQUIRE(bD.packed);
            CHECK(bC.rect.y == bA.rect.y);
            CHECK(bD.rect.y > bA.rect.y);
        }
        auto verifyRegionRowColor = [&](const SpriteAtlasRegion& region, int rowOffset, std::array<Uint8, 4> expected) {
            SDL_FRect src{float(region.rect.x), float(region.rect.y + rowOffset), float(region.rect.w), 1.0f};
            REQUIRE(SDL_RenderClear(fixture.renderer.get()));
            REQUIRE(SDL_RenderTexture(fixture.renderer.get(), region.texture, &src, nullptr));
            SurfacePtr readback{SDL_RenderReadPixels(fixture.renderer.get(), nullptr), SDL_DestroySurface};
            REQUIRE(readback);
            for (int x = 0; x < 4; ++x)
            {
                Uint8 r{}, g{}, b{}, a{};
                REQUIRE(SDL_ReadSurfacePixel(readback.get(), x, 0, &r, &g, &b, &a));
                CHECK((std::array{r, g, b, a} == expected));
            }
        };
        verifyRegionRowColor(bA, 0, {220, 40, 20, 255});
        verifyRegionRowColor(bB, 0, {20, 80, 230, 255});
        verifyRegionRowColor(bC, 0, {30, 210, 60, 255});
        verifyRegionRowColor(bD, 0, {240, 220, 40, 255});
        verifyRegionRowColor(bD, 23, {180, 90, 250, 255});
        verifyRegionRowColor(bD, 24, {180, 90, 250, 255});
    }

    // Allocate a new page when the first page is full; reject oversized sprites without leaving an empty page behind.
    SurfacePtr block{SDL_CreateSurface(10, 10, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface};
    REQUIRE(block);
    const auto regionC = atlas.packRgba(fixture.renderer.get(), *block);
    const auto regionD = atlas.packRgba(fixture.renderer.get(), *block);
    REQUIRE(regionC.packed);
    REQUIRE(regionD.packed);
    CHECK(regionC.texture != regionD.texture);
    CHECK(atlas.colorPageCount() >= 2);
    CHECK_FALSE(atlas.canPack(13, 4));
    {
        SpriteAtlas tinyAtlas(8, 12);
        const auto tooBig = tinyAtlas.packRgba(fixture.renderer.get(), *block);
        CHECK_FALSE(tooBig.packed);
        CHECK(tinyAtlas.colorPageCount() == 0);
    }

    // White masks also pack into the atlas and blend cleanly through geometry rendering.
    const std::array<Uint8, 4> alphas{0, 85, 170, 255};
    const auto maskRegion = atlas.packWhiteMask(fixture.renderer.get(), 4, 1, alphas.data(), 4);
    REQUIRE(maskRegion.packed);
    CHECK(maskRegion.rect.w == 4);
    CHECK(maskRegion.rect.h == 1);
    CHECK((atlas.maskPageCount() == 1 || atlas.colorPageCount() >= 2));

    atlas.clear();
    CHECK(atlas.colorPageCount() == 0);
    CHECK(atlas.maskPageCount() == 0);
}

TEST_CASE("SpriteAtlas publishes each sprite after its final row strip and retries the failed strip", "[render][texture]")
{
    UploadFixture fixture;
    SpriteAtlas atlas(512, 510);
    SurfacePtr shortSprite{SDL_CreateSurface(510, 8, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface};
    SurfacePtr tallSprite{SDL_CreateSurface(510, 300, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface};
    REQUIRE(shortSprite);
    REQUIRE(tallSprite);
    std::vector<int> committed;
    atlas.beginBatch();
    REQUIRE(atlas.packRgba(fixture.renderer.get(), *shortSprite,
        [&](const auto&) { committed.push_back(1); }).packed);
    REQUIRE(atlas.packRgba(fixture.renderer.get(), *tallSprite,
        [&](const auto&) { committed.push_back(2); }).packed);
    atlas.endBatchWithoutFlush();
    REQUIRE(atlas.flushOneStep() == SpriteAtlas::FlushStatus::Uploaded);
    CHECK(committed == std::vector<int>{1});
    REQUIRE(atlas.hasPendingUploads());
    atlas.setUploadFnForTesting([](SDL_Texture*, const SDL_Rect*, const void*, int) { return false; });
    CHECK(atlas.flushOneStep() == SpriteAtlas::FlushStatus::Failed);
    CHECK(committed == std::vector<int>{1});
    atlas.setUploadFnForTesting(nullptr);
    REQUIRE(atlas.flushAll());
    CHECK(committed == std::vector<int>{1, 2});
}

TEST_CASE("SpriteAtlas retains failed band and backfill uploads until retry succeeds", "[render][texture]")
{
    UploadFixture fixture;
    SurfacePtr red{SDL_CreateSurface(4, 1, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface};
    SurfacePtr blue{SDL_CreateSurface(4, 1, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface};
    REQUIRE(red);
    REQUIRE(blue);
    for (int x = 0; x < 4; ++x)
    {
        REQUIRE(SDL_WriteSurfacePixel(red.get(), x, 0, 220, 40, 20, 255));
        REQUIRE(SDL_WriteSurfacePixel(blue.get(), x, 0, 20, 80, 230, 255));
    }

    auto alwaysFail = [](SDL_Texture*, const SDL_Rect*, const void*, int) -> bool { return false; };

    SpriteAtlas atlas(64, 32);
    SpriteAtlasRegion committedBand{};
    atlas.beginBatch();
    const auto stagedBand = atlas.packRgba(fixture.renderer.get(), *red,
        [&](const SpriteAtlasRegion& region) { committedBand = region; });
    atlas.endBatchWithoutFlush();
    REQUIRE(stagedBand.packed);
    CHECK(atlas.hasPendingUploads());
    CHECK_FALSE(committedBand.packed);

    // Simulate a failed band upload: commit callbacks must not run and staged pixels must be retained.
    atlas.setUploadFnForTesting(alwaysFail);
    CHECK(atlas.flushOneStep() == SpriteAtlas::FlushStatus::Failed);
    CHECK(atlas.hasPendingUploads());
    CHECK_FALSE(committedBand.packed);

    // An immediate unbatched upload while a paused batch page is dirty must not corrupt the dirty page.
    atlas.setUploadFnForTesting(SDL_UpdateTexture);
    const auto immediate = atlas.packRgba(fixture.renderer.get(), *blue);
    REQUIRE(immediate.packed);
    CHECK(immediate.texture != stagedBand.texture);

    // Retry once uploads succeed: commits should fire and pixels should upload intact.
    CHECK(atlas.flushOneStep() == SpriteAtlas::FlushStatus::Uploaded);
    CHECK_FALSE(atlas.hasPendingUploads());
    CHECK(committedBand.packed);
    CHECK(committedBand.texture == stagedBand.texture);

    // Backfill the same shelf (dirtyStartX > 0) and verify failure preservation + retry recovery.
    SpriteAtlasRegion committedBackfill{};
    atlas.beginBatch();
    const auto stagedBackfill = atlas.packRgba(fixture.renderer.get(), *blue,
        [&](const SpriteAtlasRegion& region) { committedBackfill = region; });
    atlas.endBatchWithoutFlush();
    REQUIRE(stagedBackfill.packed);
    CHECK(stagedBackfill.rect.y == stagedBand.rect.y);
    CHECK(atlas.hasPendingUploads());

    atlas.setUploadFnForTesting(alwaysFail);
    CHECK(atlas.flushOneStep() == SpriteAtlas::FlushStatus::Failed);
    CHECK(atlas.hasPendingUploads());
    CHECK_FALSE(committedBackfill.packed);

    atlas.setUploadFnForTesting(SDL_UpdateTexture);
    CHECK(atlas.flushOneStep() == SpriteAtlas::FlushStatus::Uploaded);
    CHECK_FALSE(atlas.hasPendingUploads());
    CHECK(committedBackfill.packed);

    REQUIRE(SDL_SetRenderTarget(fixture.renderer.get(), nullptr));
    REQUIRE(SDL_SetRenderDrawColor(fixture.renderer.get(), 0, 0, 0, 0));
    SDL_FRect src{float(committedBackfill.rect.x), float(committedBackfill.rect.y), float(committedBackfill.rect.w), 1.0f};
    REQUIRE(SDL_RenderClear(fixture.renderer.get()));
    REQUIRE(SDL_RenderTexture(fixture.renderer.get(), committedBackfill.texture, &src, nullptr));
    SurfacePtr readback{SDL_RenderReadPixels(fixture.renderer.get(), nullptr), SDL_DestroySurface};
    REQUIRE(readback);
    for (int x = 0; x < 4; ++x)
    {
        Uint8 r{}, g{}, b{}, a{};
        REQUIRE(SDL_ReadSurfacePixel(readback.get(), x, 0, &r, &g, &b, &a));
        CHECK((std::array{r, g, b, a} == std::array<Uint8, 4>{20, 80, 230, 255}));
    }
}

TEST_CASE("SpriteAtlas rolls back failed immediate uploads, discards optional failures, flushes per-page, and reuses band buffers",
    "[render][texture]")
{
    UploadFixture fixture;
    SurfacePtr red{SDL_CreateSurface(4, 1, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface};
    SurfacePtr blue{SDL_CreateSurface(4, 1, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface};
    SurfacePtr tall{SDL_CreateSurface(4, 24, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface};
    REQUIRE(red);
    REQUIRE(blue);
    REQUIRE(tall);
    for (int x = 0; x < 4; ++x)
    {
        REQUIRE(SDL_WriteSurfacePixel(red.get(), x, 0, 220, 40, 20, 255));
        REQUIRE(SDL_WriteSurfacePixel(blue.get(), x, 0, 20, 80, 230, 255));
        for (int y = 0; y < 24; ++y)
        {
            REQUIRE(SDL_WriteSurfacePixel(tall.get(), x, y, 60, 200, 110, 255));
        }
    }

    auto alwaysFail = [](SDL_Texture*, const SDL_Rect*, const void*, int) -> bool { return false; };

    // 1. Immediate upload failure on a new shelf rolls back so a subsequent batch never sees dirtyStartX == 0 above bandTopY.
    {
        SpriteAtlas atlas(64, 32);
        atlas.setUploadFnForTesting(alwaysFail);
        CHECK_FALSE(atlas.packRgba(fixture.renderer.get(), *red).packed);

        atlas.setUploadFnForTesting(SDL_UpdateTexture);
        atlas.beginBatch();
        const auto lower = atlas.packRgba(fixture.renderer.get(), *tall);
        const auto revisit = atlas.packRgba(fixture.renderer.get(), *blue);
        atlas.endBatchWithoutFlush();
        REQUIRE(lower.packed);
        REQUIRE(revisit.packed);
        CHECK(atlas.flushOneStep() == SpriteAtlas::FlushStatus::Uploaded);
        CHECK_FALSE(atlas.hasPendingUploads());

        // Recycled band buffer must be acquired on the next new-shelf band instead of sitting idle.
        CHECK(atlas.reusableBandCapacityForTesting() > 0);
        SurfacePtr taller{SDL_CreateSurface(4, 26, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface};
        REQUIRE(taller);
        atlas.beginBatch();
        const auto nextBand = atlas.packRgba(fixture.renderer.get(), *taller);
        REQUIRE(nextBand.packed);
        CHECK(nextBand.rect.y > revisit.rect.y);
        CHECK(atlas.reusableBandCapacityForTesting() == 0);
        atlas.endBatch();
    }

    // 2. Optional staged uploads discard cleanly on upload failure without stalling preload.
    {
        SpriteAtlas atlas(64, 32);
        bool uploaded = false;
        bool discarded = false;
        atlas.beginBatch();
        const auto staged = atlas.packRgba(
            fixture.renderer.get(), *red,
            [&](const SpriteAtlasRegion&) { uploaded = true; },
            [&]() { discarded = true; },
            true);
        atlas.endBatchWithoutFlush();
        REQUIRE(staged.packed);

        atlas.setUploadFnForTesting(alwaysFail);
        CHECK(atlas.flushOneStep() == SpriteAtlas::FlushStatus::DiscardedOptional);
        CHECK_FALSE(atlas.hasPendingUploads());
        CHECK_FALSE(uploaded);
        CHECK(discarded);
    }

    // 3. flushPageFor() flushes only the target page and leaves unrelated dirty pages pending.
    {
        SpriteAtlas atlas(16, 12);
        SurfacePtr block{SDL_CreateSurface(10, 10, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface};
        REQUIRE(block);
        bool pageACommitted = false;
        bool pageBCommitted = false;
        atlas.beginBatch();
        const auto regA = atlas.packRgba(fixture.renderer.get(), *block,
            [&](const SpriteAtlasRegion&) { pageACommitted = true; });
        const auto regB = atlas.packRgba(fixture.renderer.get(), *block,
            [&](const SpriteAtlasRegion&) { pageBCommitted = true; });
        atlas.endBatchWithoutFlush();
        REQUIRE(regA.packed);
        REQUIRE(regB.packed);
        REQUIRE(regA.texture != regB.texture);

        CHECK(atlas.flushPageFor(regA.texture));
        CHECK(pageACommitted);
        CHECK_FALSE(pageBCommitted);
        CHECK(atlas.hasPendingUploads());

        CHECK(atlas.flushAll());
        CHECK(pageBCommitted);
        CHECK_FALSE(atlas.hasPendingUploads());
    }
}

TEST_CASE("Direct PNG decoder falls back past corrupt WebP in decodeRawSource and decodes concurrently", "[render][texture]")
{
    // 1x1 solid red PNG (RGBA = 255, 0, 0, 255).
    static constexpr auto validPng = std::to_array<unsigned char>({
        0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52,
        0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x06, 0x00, 0x00, 0x00, 0x1f, 0x15, 0xc4,
        0x89, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0xf8, 0xcf, 0xc0, 0xf0,
        0x1f, 0x00, 0x05, 0x00, 0x01, 0xff, 0x89, 0x99, 0x3d, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45,
        0x4e, 0x44, 0xae, 0x42, 0x60, 0x82,
    });
    const std::string corruptWebp("RIFF\x10\x00\x00\x00WEBPVP8 corrupted", 26);
    const std::string validPngBytes(reinterpret_cast<const char*>(validPng.data()), validPng.size());

    // Within a single decodeRawSource() call, a corrupt WebP candidate must fall through to the valid PNG candidate.
    TextureWarpper::RawSource fallbackSource;
    fallbackSource.fightSprite = true;
    fallbackSource.candidates.push_back({corruptWebp, {}});
    fallbackSource.candidates.push_back({validPngBytes, {}});
    const auto fallbackDecoded = TextureWarpper::decodeRawSource(fallbackSource);
    REQUIRE(fallbackDecoded.rgba);
    CHECK(fallbackDecoded.rgba->w == 1);
    CHECK(fallbackDecoded.rgba->h == 1);
    CHECK(fallbackDecoded.alphaBounds.w == 1);
    REQUIRE(fallbackDecoded.whiteAlpha.size() == 1);
    CHECK(fallbackDecoded.whiteAlpha[0] == 255);
    {
        Uint8 r{}, g{}, b{}, a{};
        REQUIRE(SDL_ReadSurfacePixel(fallbackDecoded.rgba.get(), 0, 0, &r, &g, &b, &a));
        CHECK((std::array{r, g, b, a} == std::array<Uint8, 4>{255, 0, 0, 255}));
    }

    fallbackSource.fightSprite = false;
    fallbackSource.extractWhiteAlpha = true;
    const auto foreground = TextureWarpper::decodeRawSource(fallbackSource);
    REQUIRE(foreground.rgba);
    CHECK(foreground.whiteAlpha == std::vector<Uint8>{255});
    CHECK(foreground.alphaBounds.w == 0);

    std::vector<std::future<DecodedSpriteSurface>> futures;
    for (int i = 0; i < 16; ++i)
    {
        futures.push_back(std::async(std::launch::async, [&]() {
            return decodeSpriteFromMemory(validPngBytes, false, true, true);
        }));
    }
    for (auto& f : futures)
    {
        const auto decoded = f.get();
        REQUIRE(decoded.rgba);
        CHECK(decoded.rgba->w == 1);
        CHECK(decoded.rgba->h == 1);
        CHECK(decoded.alphaBounds.w == 1);
        CHECK(decoded.alphaBounds.h == 1);
        REQUIRE(decoded.whiteAlpha.size() == 1);
        CHECK(decoded.whiteAlpha[0] == 255);
        Uint8 r{}, g{}, b{}, a{};
        REQUIRE(SDL_ReadSurfacePixel(decoded.rgba.get(), 0, 0, &r, &g, &b, &a));
        CHECK((std::array{r, g, b, a} == std::array<Uint8, 4>{255, 0, 0, 255}));
    }
}

TEST_CASE("Fight decode preserves authored alpha in the texture, bounds and white mask", "[render][texture]")
{
    constexpr int w = 16, h = 16;
    SurfacePtr surface{SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface};
    REQUIRE(surface);
    std::array<Uint8, w * h> alpha{};
    for (int y = 9; y < h; ++y)
        for (int x = 1; x < w - 1; ++x)
            if ((x + y) % 2 == 0) alpha[y * w + x] = 212;

    for (int i = 0; i < w * h; ++i)
        REQUIRE(SDL_WriteSurfacePixel(surface.get(), i % w, i / w, 3, 3, 3, alpha[i]));

    std::array<char, 8192> bytes{};
    auto* stream = SDL_IOFromMem(bytes.data(), bytes.size());
    REQUIRE(stream);
    REQUIRE(SDL_SavePNG_IO(surface.get(), stream, false));
    const auto size = SDL_TellIO(stream);
    REQUIRE(SDL_CloseIO(stream));

    SpriteRawSource source;
    source.fightSprite = true;
    source.candidates.push_back({std::string(bytes.data(), size), {}});
    const auto decoded = decodeSpriteCandidates(source);
    REQUIRE(decoded.rgba);
    CHECK(decoded.alphaBounds.x == 1);
    CHECK(decoded.alphaBounds.y == 9);
    CHECK(decoded.alphaBounds.w == w - 2);
    CHECK(decoded.alphaBounds.h == h - 9);
    REQUIRE(decoded.whiteAlpha.size() == alpha.size());
    for (int i = 0; i < w * h; ++i)
    {
        Uint8 r{}, g{}, b{}, a{};
        REQUIRE(SDL_ReadSurfacePixel(decoded.rgba.get(), i % w, i / w, &r, &g, &b, &a));
        CHECK(a == alpha[i]);
        CHECK(decoded.whiteAlpha[i] == alpha[i]);
    }

    source.pixelsPerUnit = 2;
    source.computeShadowFootprint = true;
    const auto hd = decodeSpriteCandidates(source);
    REQUIRE(hd.rgba);
    CHECK(hd.cropOrigin.x == 0);
    CHECK(hd.cropOrigin.y == 3);
    CHECK(hd.rgba->w == 16);
    CHECK(hd.rgba->h == 10);
    CHECK(hd.alphaBounds.y == 3);
    CHECK(hd.shadowFootprint.solidBounds.y == 3);
    REQUIRE(hd.whiteAlpha.size() == 160);
    for (int y = 0; y < hd.rgba->h; ++y)
        for (int x = 0; x < hd.rgba->w; ++x)
        {
            Uint8 r{}, g{}, b{}, a{};
            REQUIRE(SDL_ReadSurfacePixel(hd.rgba.get(), x, y, &r, &g, &b, &a));
            CHECK(a == alpha[(y + hd.cropOrigin.y * 2) * w + x]);
            CHECK(a == hd.whiteAlpha[y * hd.rgba->w + x]);
        }
}
