#pragma once
#include "Engine.h"
#include "SimpleCC.h"
#include "UiTypes.h"
#include <map>
#include <string>
#include <unordered_map>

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
    // 直接繪製到目前的 SDL 目標，供場景與 UI 後端使用。
    int renderText(const std::string& text, int size, int x, int y, Color color, uint8_t alpha,
        int logicalAdvanceSize = 0, float advanceScale = 1);
    void clearBuffer();
    int getBufferSize();
    static int getTextDrawSize(const std::string& text);

    bool isSimplified() const { return simplified_ != 0; }

    void setSimplified(int s) { simplified_ = s; }

    std::string localize(const std::string& str);

    std::string T2S(const std::string& str) { return cct2s_.conv(str); }

    std::string S2T(const std::string& str) { return ccs2t_.conv(str); }

private:
    Font();

    std::string fontnamec_;
    std::string fontnamee_;

    int stat_message_ = 0;

    int simplified_ = 1;

    std::map<uint32_t, std::map<int, Texture*>> buffer_;    //缓存画过的字体

    std::unordered_map<std::string, std::string> t2s_buffer_;    //缓存繁体转简体的结果

    SimpleCC cct2s_;
    SimpleCC ccs2t_;
};
