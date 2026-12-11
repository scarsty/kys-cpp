#ifndef KYS_SRC_UI_RENDERER_H
#define KYS_SRC_UI_RENDERER_H

#include "UiTypes.h"

#include "Engine.h"
#include "TextureManager.h"
#include <optional>
#include <set>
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

    void drawText(const std::string& text, int size, int x, int y, Color color, uint8_t alpha,
        bool logicalAdvances = false);
    void fillColor(Color color, int x, int y, int w, int h, BlendMode blend = BLENDMODE_BLEND);
    void drawLine(Color color, UiPoint start, UiPoint end, BlendMode blend = BLENDMODE_BLEND);
    void fillRoundedRect(Color color, int x, int y, int w, int h, int radius,
        BlendMode blend = BLENDMODE_BLEND);
    void drawRoundedRect(Color color, int x, int y, int w, int h, int radius,
        BlendMode blend = BLENDMODE_BLEND);
    void drawAnimatedRoundedRect(Color color, int x, int y, int w, int h, int radius,
        double phase, int dotCount = 2, double dotLength = 0.12, BlendMode blend = BLENDMODE_BLEND);
    void drawTexture(TextureWarpper* texture, int x, int y,
        const TextureManager::RenderInfo& info = { }, int w = -1, int h = -1);
    void drawTexture(const std::string& group, int id, int x, int y,
        const TextureManager::RenderInfo& info = { }, int w = -1, int h = -1);
    void drawAsset(std::string_view group, int id, UiRect frame, bool bottomAligned,
        std::optional<Color> tint);
    void execute();
    void pushClip(UiRect frame);
    void popClip();

    class Drawing;
    class Recording;
    [[nodiscard]] Recording record(Drawing& drawing);
    void draw(const Drawing& drawing);

private:
    UIRenderer() = default;
    UIRenderer(const UIRenderer&) = delete;
    UIRenderer& operator=(const UIRenderer&) = delete;

    struct TextCommand
    {
        std::string text;
        int size;
        int x;
        int y;
        Color color;
        uint8_t alpha;
        bool logicalAdvances;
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
        UiPoint start;
        UiPoint end;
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

    struct ClipCommand
    {
        std::optional<UiRect> frame;
    };

    struct AssetCommand
    {
        const std::string* group;
        int id;
        UiRect frame;
        bool bottomAligned;
        std::optional<Color> tint;
    };

    using Command = std::variant<TextCommand, FillCommand, LineCommand, RoundedRectCommand,
        AnimatedRoundedRectCommand, TextureCommand, ClipCommand, AssetCommand>;

    std::vector<Command> commands_;
    // Recorded drawings can outlive a frame. Set entries keep stable addresses.
    std::set<std::string, std::less<>> asset_groups_;
    std::vector<Command>* destination_ = &commands_;
};

class UIRenderer::Drawing
{
    friend class UIRenderer;
    std::vector<Command> commands_;
};

// Records synchronous draw calls directly into the target surface/context and restores the outer destination on scope exit.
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
    std::vector<Command>* previous_{ };
};

#endif // KYS_SRC_UI_RENDERER_H
