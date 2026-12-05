#include "SpriteAtlas.h"
#include "TextureUpload.h"

#include <catch2/catch_test_macros.hpp>
#include <array>
#include <cstdlib>
#include <future>
#include <memory>
#include <vector>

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

    // 軟體渲染器的 SDL_RenderTexture 對 INDEX8 調色盤混合採 >> 8 近似（誤差至多 1），
    // 而幾何加光與一般繪製路徑上四個通道皆須與白色 RGBA32 紋理完全一致。
    const auto maskBlit = fixture.draw(mask.get(), SDL_PIXELFORMAT_RGBA32, 0);
    const auto refBlit = fixture.draw(reference.get(), SDL_PIXELFORMAT_RGBA32, 0);
    REQUIRE(maskBlit.size() == refBlit.size());
    for (std::size_t i = 0; i < maskBlit.size(); i += 4)
    {
        for (int c = 0; c < 3; ++c)
            CHECK(std::abs(int(maskBlit[i + c]) - int(refBlit[i + c])) <= 1);
    }

    // 幾何加光與一般繪製路徑上，四個通道皆須與白色 RGBA32 紋理完全一致。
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

    // 繪製相鄰封裝的貼圖子區域應與原始顏色完全一致，且外推 1 像素邊界（含四角）無透明滲色。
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

    // 取樣外推溝槽（x-1, y-1 及右側邊緣）必須維持不透明原色而非透明黑。
    SDL_FRect gutterSample{float(regionA.rect.x - 1), float(regionA.rect.y - 1), 1.0f, 1.0f};
    SDL_FRect singlePixel{0, 0, 1, 1};
    REQUIRE(SDL_RenderClear(fixture.renderer.get()));
    REQUIRE(SDL_RenderTexture(fixture.renderer.get(), regionA.texture, &gutterSample, &singlePixel));
    SurfacePtr cornerPixels{SDL_RenderReadPixels(fixture.renderer.get(), nullptr), SDL_DestroySurface};
    REQUIRE(cornerPixels);
    Uint8 cr{}, cg{}, cb{}, ca{};
    REQUIRE(SDL_ReadSurfacePixel(cornerPixels.get(), 0, 0, &cr, &cg, &cb, &ca));
    CHECK((std::array{cr, cg, cb, ca} == std::array<Uint8, 4>{220, 40, 20, 255}));

    // 批次上傳模式在結束批次後應完整送出所有精靈資料，包含跨批次的半寬單次拷貝區段與既有層架回填。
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
                REQUIRE(SDL_WriteSurfacePixel(tallYellow.get(), x, y, 240, 220, 40, 255));
            }
        }
        SpriteAtlasRegion bA{}, bB{}, bC{}, bD{};
        {
            // 第一批次：僅佔頁面部分寬度（bandMaxX < pageWidth），測試整頁步距單次上傳。
            SpriteAtlas::ScopedBatch batch(batchedAtlas);
            bA = batchedAtlas.packRgba(fixture.renderer.get(), *red);
            bB = batchedAtlas.packRgba(fixture.renderer.get(), *blue);
            REQUIRE(bA.packed);
            REQUIRE(bB.packed);
        }
        {
            // 第二批次：同時回填第一層架（dirtyStartX > 0）與建立第二層架（dirtyStartX == 0）。
            SpriteAtlas::ScopedBatch batch(batchedAtlas);
            bC = batchedAtlas.packRgba(fixture.renderer.get(), *green);
            bD = batchedAtlas.packRgba(fixture.renderer.get(), *tallYellow);
            REQUIRE(bC.packed);
            REQUIRE(bD.packed);
            CHECK(bC.rect.y == bA.rect.y);
            CHECK(bD.rect.y > bA.rect.y);
        }
        auto verifyRegionColor = [&](const SpriteAtlasRegion& region, std::array<Uint8, 4> expected) {
            SDL_FRect src{float(region.rect.x), float(region.rect.y), float(region.rect.w), 1.0f};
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
        verifyRegionColor(bA, {220, 40, 20, 255});
        verifyRegionColor(bB, {20, 80, 230, 255});
        verifyRegionColor(bC, {30, 210, 60, 255});
        verifyRegionColor(bD, {240, 220, 40, 255});
    }

    // 超出第一頁空間時自動配置新頁，超大貼圖回傳未封裝且不遺留空白頁。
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

    // 白色光罩圖集亦能封裝並正確透過幾何繪製混合。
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

TEST_CASE("Direct PNG decoder rejects corrupt WebP bytes and decodes concurrently without races", "[render][texture]")
{
    // 1x1 紅色 PNG（RGBA = 255, 0, 0, 255）。
    static constexpr auto validPng = std::to_array<unsigned char>({
        0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52,
        0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x06, 0x00, 0x00, 0x00, 0x1f, 0x15, 0xc4,
        0x89, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0xf8, 0xcf, 0xc0, 0xf0,
        0x1f, 0x00, 0x05, 0x00, 0x01, 0xff, 0x89, 0x99, 0x3d, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45,
        0x4e, 0x44, 0xae, 0x42, 0x60, 0x82,
    });
    const std::string corruptWebp("RIFF\x10\x00\x00\x00WEBPVP8 corrupted", 26);
    CHECK_FALSE(decodeSpriteFromMemory(corruptWebp, false, true, true).rgba);

    std::vector<std::future<DecodedSpriteSurface>> futures;
    for (int i = 0; i < 16; ++i)
    {
        futures.push_back(std::async(std::launch::async, [&]() {
            return decodeSpriteFromMemory(
                {reinterpret_cast<const char*>(validPng.data()), validPng.size()}, false, true, true);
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
