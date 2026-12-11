#include "Font.h"
#include "GameUtil.h"
#include "DisplayText.h"
#include "TextureManager.h"
#include "UIRenderer.h"
#include <algorithm>
#include <cstring>
#include <iostream>
#include <memory>

Font::Font()
{
    fontnamec_ = GameUtil::fontPath() + "chinese.ttf";
    fontnamee_ = GameUtil::fontPath() + "english.ttf";
    cct2s_.init({ GameUtil::PATH() + "cc/TSPhrases.txt", GameUtil::PATH() + "cc/TSCharacters.txt" });
    ccs2t_.init({ GameUtil::PATH() + "cc/STPhrases.txt", GameUtil::PATH() + "cc/STCharacters.txt" });
}

UiRect Font::getBoxSize(int textLen, int size, int x, int y)
{
    return { x - 10, y - 3, size * textLen / 2 + 20, size + 6 };
}

int Font::utf8CharLength(unsigned char c)
{
    return KysChess::utf8DisplayTextCharacterLength(c);
}

int Font::utf8DisplayWidth(unsigned char c)
{
    return KysChess::utf8DisplayTextCharacterWidth(c);
}

// Accepts UTF-8 only and queues draw calls for deferred rendering.
// Returns the estimated line count.
int Font::draw(const std::string& text, int size, int x, int y, Color color, uint8_t alpha)
{
    if (text.empty() || size <= 0 || alpha == 0)
    {
        return 0;
    }

    UIRenderer::getInstance()->drawText(text, size, x, y, color, alpha);

    int lines = 1;
    for (char c : text)
    {
        if (c == '\n')
        {
            lines++;
        }
    }
    return lines;
}

const std::string& Font::localize(const std::string& str)
{
    if (!simplified_ || std::ranges::all_of(str, [](unsigned char c) { return c < 128; }))
    {
        return str;
    }

    auto& cached = t2s_buffer_[str];
    if (cached.empty())
    {
        cached = cct2s_.conv(str);
    }
    return cached;
}

Font::AtlasPage* Font::allocateAtlasPage(int minWidth, int minHeight)
{
    auto* engine = Engine::getInstance();
    const int maxTex = engine->getMaxTextureSize();
    const int defaultSize = maxTex > 0 ? std::min(1024, maxTex) : 1024;
    const int pageW = std::max(defaultSize, minWidth);
    const int pageH = std::max(defaultSize, minHeight);
    auto* texture = SDL_CreateTexture(engine->getRenderer(), SDL_PIXELFORMAT_RGBA32,
        SDL_TEXTUREACCESS_STATIC, pageW, pageH);
    if (!texture) return nullptr;
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
    // Zero-initialize transparent atlas background so linear filtering does not bleed across glyph borders.
    std::vector<uint8_t> zeros(static_cast<std::size_t>(pageW) * pageH * 4, 0);
    SDL_UpdateTexture(texture, nullptr, zeros.data(), pageW * 4);
    atlas_pages_.push_back({texture, pageW, pageH});
    return &atlas_pages_.back();
}

const Font::GlyphEntry* Font::getOrInsertGlyph(uint32_t code, int size, std::string_view glyph)
{
    const uint64_t key = (static_cast<uint64_t>(code) << 16) | static_cast<uint16_t>(std::clamp(size, 0, 65535));
    if (const auto found = glyphs_.find(key); found != glyphs_.end())
    {
        return &found->second;
    }

    auto* engine = Engine::getInstance();
    const auto& fontname = (code < 128) ? fontnamee_ : fontnamec_;
    std::unique_ptr<Surface, decltype(&SDL_DestroySurface)> raw{
        engine->createTextSurface(fontname, std::string(glyph), size, { 255, 255, 255, 255 }),
        SDL_DestroySurface};
    if (!raw || raw->w <= 0 || raw->h <= 0)
    {
        auto [it, _] = glyphs_.emplace(key, GlyphEntry{});
        return &it->second;
    }

    std::unique_ptr<Surface, decltype(&SDL_DestroySurface)> converted{nullptr, SDL_DestroySurface};
    if (raw->format != SDL_PIXELFORMAT_RGBA32)
    {
        converted.reset(SDL_ConvertSurface(raw.get(), SDL_PIXELFORMAT_RGBA32));
        if (!converted) return nullptr;
    }
    const auto& surface = converted ? *converted : *raw;

    const int paddedW = surface.w + 1;
    const int paddedH = surface.h + 1;
    AtlasPage* page = nullptr;
    for (auto& candidate : atlas_pages_)
    {
        if (candidate.nextX + paddedW <= candidate.width && candidate.nextY + paddedH <= candidate.height)
        {
            page = &candidate;
            break;
        }
        if (1 + paddedW <= candidate.width && candidate.nextY + candidate.shelfHeight + paddedH <= candidate.height)
        {
            candidate.nextX = 1;
            candidate.nextY += candidate.shelfHeight;
            candidate.shelfHeight = 0;
            page = &candidate;
            break;
        }
    }
    if (!page)
    {
        page = allocateAtlasPage(surface.w + 2, surface.h + 2);
        if (!page) return nullptr;
    }

    const SDL_Rect dst{page->nextX, page->nextY, surface.w, surface.h};
    if (!SDL_UpdateTexture(page->texture, &dst, surface.pixels, surface.pitch))
    {
        return nullptr;
    }

    const float invW = 1.0f / page->width;
    const float invH = 1.0f / page->height;
    GlyphEntry entry{
        page->texture,
        dst.x * invW,
        dst.y * invH,
        (dst.x + dst.w) * invW,
        (dst.y + dst.h) * invH,
        surface.w,
        surface.h
    };
    page->nextX += paddedW;
    page->shelfHeight = std::max(page->shelfHeight, paddedH);
    auto [it, _] = glyphs_.emplace(key, entry);
    return &it->second;
}

// Render text in batches onto the current render target.
// size is in render-target pixels; (x, y) are render-target coordinates.
int Font::renderText(const std::string& text, int size, int x, int y, Color color, uint8_t alpha,
    int logicalAdvanceSize, float advanceScale)
{
    if (text.empty() || size <= 0 || alpha == 0)
    {
        return 0;
    }
    int line = 1;
    std::size_t p = 0;
    const int advanceSize = logicalAdvanceSize ? logicalAdvanceSize : size;
    int advance{};
    const auto& localized = localize(text);

    auto* engine = Engine::getInstance();
    const SDL_FColor fcolor{
        color.r / 255.0f,
        color.g / 255.0f,
        color.b / 255.0f,
        alpha / 255.0f
    };

    Texture* activePage = nullptr;
    batch_vertices_.clear();
    batch_indices_.clear();
    const auto flushBatch = [&] {
        if (activePage && !batch_vertices_.empty())
        {
            engine->renderTexturedGeometry(activePage, batch_vertices_, batch_indices_);
            batch_vertices_.clear();
            batch_indices_.clear();
        }
    };

    while (p < localized.size())
    {
        const auto glyph = KysChess::nextDisplayGlyph(localized, p);
        uint32_t c{};
        std::memcpy(&c, glyph.data(), glyph.size());
        if (c == '\n')
        {
            y += size;
            advance = 0;
            line++;
            continue;
        }
        if (c > ' ')
        {
            if (const auto* entry = getOrInsertGlyph(c, size, glyph); entry && entry->page)
            {
                if (activePage && activePage != entry->page) flushBatch();
                activePage = entry->page;

                int x1 = x + static_cast<int>(advance * advanceScale);
                int y1 = y;
                int drawW = entry->w;
                int drawH = entry->h;
                if (c < 128)
                {
                    const int w = size / 2;
                    drawW = (std::min)(entry->w, w);
                    drawH = size;
                    x1 += (w - drawW) / 2;
                    y1 = y + (std::max)(1, size / 24);
                }

                const float left = static_cast<float>(x1);
                const float top = static_cast<float>(y1);
                const float right = left + static_cast<float>(drawW);
                const float bottom = top + static_cast<float>(drawH);
                const int base = static_cast<int>(batch_vertices_.size());
                batch_vertices_.push_back({{left, top}, fcolor, {entry->u0, entry->v0}});
                batch_vertices_.push_back({{right, top}, fcolor, {entry->u1, entry->v0}});
                batch_vertices_.push_back({{right, bottom}, fcolor, {entry->u1, entry->v1}});
                batch_vertices_.push_back({{left, bottom}, fcolor, {entry->u0, entry->v1}});
                batch_indices_.insert(batch_indices_.end(), {base, base + 1, base + 2, base + 2, base + 3, base});
            }
        }
        advance += c < 128 ? advanceSize / 2 : advanceSize;
    }
    flushBatch();
    return line;
}

std::size_t Font::warmNextGlyph(std::string_view text, std::size_t offset, int logicalSize)
{
    const auto glyph = KysChess::nextDisplayGlyph(text, offset);
    uint32_t code{};
    std::memcpy(&code, glyph.data(), glyph.size());
    auto* engine = Engine::getInstance();
    int x, y, width, height;
    engine->getPresentRect(x, y, width, height);
    const int size = std::max(1, int(logicalSize * (float(width) / engine->getUIWidth())));
    if (code > ' ') getOrInsertGlyph(code, size, glyph);
    return offset;
}

void Font::drawWithBox(const std::string& text, int size, int x, int y, Color color, uint8_t alpha, uint8_t alpha_box)
{
    auto r = getBoxSize(getTextDrawSize(text), size, x, y);
    const int radius = 6;
    const Color background{ 0, 0, 0, uint8_t(alpha_box * 128 / 255) };
    const Color outline{ 180, 170, 140, uint8_t(alpha_box * 200 / 255) };
    UIRenderer::getInstance()->fillRoundedRect(background, r.x, r.y, r.w, r.h, radius);
    UIRenderer::getInstance()->drawRoundedRect(outline, r.x, r.y, r.w, r.h, radius);
    draw(text, size, x, y, color, alpha);
}

void Font::drawWithBoxCentered(const std::string& text, int size, int y, Color color, uint8_t alpha, uint8_t alpha_box)
{
    int textW = size * getTextDrawSize(text) / 2;
    int x = Engine::getInstance()->getUIWidth() / 2 - textW / 2;
    drawWithBox(text, size, x, y, color, alpha, alpha_box);
}

void Font::clearBuffer()
{
    for (auto& page : atlas_pages_)
    {
        Engine::destroyTexture(page.texture);
    }
    atlas_pages_.clear();
    glyphs_.clear();
}

int Font::getBufferSize()
{
    return static_cast<int>(glyphs_.size());
}

int Font::getTextDrawSize(const std::string& text)
{
    return KysChess::displayTextWidth(text);
}
