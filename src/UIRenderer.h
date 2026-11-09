#pragma once

#include "Engine.h"
#include "TextureManager.h"
#include <string>
#include <variant>
#include <vector>
#include <optional>
#include <functional>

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
        const TextureManager::RenderInfo& info = {}, int w = -1, int h = -1);
    void drawTexture(Texture* texture, const Rect& rect, Color color);
    void execute();
    void pushClip(SDL_Rect frame);
    void popClip();
    bool isExecuting() const { return executing_; }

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

public:
    class Drawing
    {
        friend class UIRenderer;
        std::vector<Command> commands_;
    };
    Drawing compose(const std::function<void()>& layout);
    void draw(const Drawing& drawing);

private:
    std::vector<Command> commands_;
    bool executing_ = false;
};
