#ifndef KYS_SRC_FONT_H
#define KYS_SRC_FONT_H

#include "Engine.h"
#include "SimpleCC.h"
#include "UiTypes.h"
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

class Font
{
public:
    static Font* getInstance()
    {
        static Font f;
        return &f;
    }

    static int utf8CharLength(unsigned char c);
    static int utf8DisplayWidth(unsigned char c);
    static UiRect getBoxSize(int textLen, int size, int x, int y);

    void setStatMessage(int s) { stat_message_ = s; }

    int draw(const std::string& text, int size, int x, int y, Color color = { 255, 255, 255, 255 }, uint8_t alpha = 255);
    void drawWithBox(const std::string& text, int size, int x, int y, Color color = { 255, 255, 255, 255 }, uint8_t alpha = 255, uint8_t alpha_box = 255);
    void drawWithBoxCentered(const std::string& text, int size, int y, Color color = { 255, 255, 255, 255 }, uint8_t alpha = 255, uint8_t alpha_box = 255);
    // Draw directly to the current SDL render target for scenes and UI backends.
    int renderText(const std::string& text, int size, int x, int y, Color color, uint8_t alpha,
        int logicalAdvanceSize = 0, float advanceScale = 1);
    const std::string& localize(const std::string& str);
    std::size_t warmNextGlyph(std::string_view text, std::size_t offset, int logicalSize);
    void clearBuffer();
    int getBufferSize();
    static int getTextDrawSize(const std::string& text);

    bool isSimplified() const { return simplified_ != 0; }

    void setSimplified(int s) { simplified_ = s; }

    std::string T2S(const std::string& str) { return cct2s_.conv(str); }

    std::string S2T(const std::string& str) { return ccs2t_.conv(str); }

private:
    struct AtlasPage
    {
        Texture* texture{};
        int width{};
        int height{};
        int nextX = 1;
        int nextY = 1;
        int shelfHeight{};
    };

    struct GlyphEntry
    {
        Texture* page{};
        float u0{}, v0{}, u1{}, v1{};
        int w{}, h{};
    };

    Font();
    const GlyphEntry* getOrInsertGlyph(uint32_t code, int size, std::string_view glyph);
    AtlasPage* allocateAtlasPage(int minWidth, int minHeight);

    std::string fontnamec_;
    std::string fontnamee_;

    int stat_message_ = 0;

    int simplified_ = 1;

    std::vector<AtlasPage> atlas_pages_;
    std::unordered_map<uint64_t, GlyphEntry> glyphs_;
    std::vector<SDL_Vertex> batch_vertices_;
    std::vector<int> batch_indices_;

    std::unordered_map<std::string, std::string> t2s_buffer_;    // Cache Traditional-to-Simplified conversions

    SimpleCC cct2s_;
    SimpleCC ccs2t_;
};

#endif // KYS_SRC_FONT_H
