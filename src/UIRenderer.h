#pragma once

#include "Engine.h"
#include "TextureManager.h"
#include <optional>
#include <string>
#include <variant>
#include <vector>

class UIRenderer
{
public:
    static UIRenderer* getInstance()
    {
        static UIRenderer renderer;
        return &renderer;
    }

    void drawText(const std::string& text, int size, int x, int y, Color color, uint8_t alpha);
    void fillColor(Color color, int x, int y, int w, int h, BlendMode blend = BLENDMODE_BLEND);
    void drawLine(Color color, FPoint start, FPoint end, BlendMode blend = BLENDMODE_BLEND);
    void fillRoundedRect(Color color, int x, int y, int w, int h, int radius,
        BlendMode blend = BLENDMODE_BLEND);
    void drawRoundedRect(Color color, int x, int y, int w, int h, int radius,
        BlendMode blend = BLENDMODE_BLEND);
    void drawAnimatedRoundedRect(Color color, int x, int y, int w, int h, int radius,
        double phase, int dotCount, double dotLength, BlendMode blend = BLENDMODE_BLEND);
    void drawTexture(TextureWarpper* texture, int x, int y,
        const TextureManager::RenderInfo& info = { }, int w = -1, int h = -1);
    void drawTexture(Texture* texture, const Rect& rect, Color color);
    void execute();
    void pushClip(SDL_Rect frame);
    void popClip();

    bool isExecuting() const { return executing_; }

    class Drawing;
    class Recording;
    [[nodiscard]] Recording record(Drawing& drawing);
    void draw(const Drawing& drawing);

private:
    struct TextCommand
    {
        std::string text;
        int size;
        int x;
        int y;
        Color color;
        uint8_t alpha;
    };

    struct FillCommand
    {
        Color color;
        int x;
        int y;
        int w;
        int h;
        BlendMode blend;
    };

    struct LineCommand
    {
        Color color;
        FPoint start;
        FPoint end;
        BlendMode blend;
    };

    struct RoundedRectCommand
    {
        Color color;
        int x;
        int y;
        int w;
        int h;
        int radius;
        BlendMode blend;
        bool filled;
    };

    struct AnimatedRoundedRectCommand
    {
        Color color;
        int x;
        int y;
        int w;
        int h;
        int radius;
        double phase;
        int dotCount;
        double dotLength;
        BlendMode blend;
    };

    struct TextureCommand
    {
        TextureWarpper* texture;
        int x;
        int y;
        TextureManager::RenderInfo info;
        int w;
        int h;
    };

    struct RawTextureCommand
    {
        Texture* texture;
        Rect rect;
        Color color;
    };

    struct ClipCommand
    {
        std::optional<SDL_Rect> frame;
    };

    using Command = std::variant<TextCommand, FillCommand, LineCommand, RoundedRectCommand,
        AnimatedRoundedRectCommand, TextureCommand, RawTextureCommand, ClipCommand>;

    std::vector<Command> commands_;
    bool executing_ = false;
};

class UIRenderer::Drawing
{
    friend class UIRenderer;
    std::vector<Command> commands_;
};

// 將同步繪製直接記錄到指定內容；離開範圍後恢復外層的繪製目的地。
class UIRenderer::Recording
{
public:
    Recording(const Recording&) = delete;
    Recording& operator=(const Recording&) = delete;
    ~Recording();

private:
    friend class UIRenderer;
    Recording(UIRenderer& renderer, Drawing& drawing);
    UIRenderer& renderer_;
    Drawing& drawing_;
};
