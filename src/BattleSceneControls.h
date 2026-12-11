#ifndef KYS_SRC_BATTLE_SCENE_CONTROLS_H
#define KYS_SRC_BATTLE_SCENE_CONTROLS_H

#include "PointerInput.h"

#include <array>
#include <optional>
#include <span>
#include <vector>

enum class BattleControlId
{
    None,
    Speed,
    PaperView,
    CameraMode,
    Log,
    Pause,
    Surrender,
    InspectorPrevious,
    InspectorNext,
    InspectorBody,
    InspectorEffects,
    Count
};

class BattleControlLayout
{
public:
    void set(BattleControlId id, UiRect rect) { rects_[static_cast<size_t>(id)] = rect; }

    std::optional<UiRect> rect(BattleControlId id) const;
    BattleControlId hitTest(UiPoint point) const;

private:
    std::array<std::optional<UiRect>, static_cast<size_t>(BattleControlId::Count)> rects_{};
};

BattleControlLayout makeBattleControlLayout(int uiWidth);

inline constexpr int battleClockTop = 16;
inline constexpr int battleClockHeight = 32;

struct BattleInspectorPage
{
    int firstRow{ };
    int rowCount{ };
    int height{ };
};

// Fixed logical canvas; the left column owns its vertical space and the bottom bar does not shift with effect count.
struct BattleInspectorLayout
{
    static constexpr UiRect summary{ 304, 560, 960, 144 };
    // Reserve the bottom-left corner for browser floating window controls.
    static constexpr UiRect previous{ 104, 656, 40, 36 };
    static constexpr UiRect next{ 240, 656, 40, 36 };
    static constexpr int effectGap = 4;
    static constexpr int effectHeader = 36;
    static constexpr int effectFooter = 52;
    static constexpr int effectTop = battleClockTop + battleClockHeight + 12;
    static constexpr int effectBottom = 704;
    static constexpr int effectMaxHeight = effectBottom - effectTop;
    static constexpr int effectCapacity = effectMaxHeight - effectHeader - effectFooter;
    UiRect effects{ };
    std::vector<BattleInspectorPage> pages;
    int page{ };
};

BattleInspectorLayout makeBattleInspectorLayout(std::span<const int> cardHeights, int page);
void addBattleInspectorControls(BattleControlLayout& controls, const BattleInspectorLayout& inspector);

class BattleControlCapture
{
public:
    BattleControlId onDown(PointerIdentity pointer, UiPoint point, const BattleControlLayout& layout);
    BattleControlId onUp(PointerIdentity pointer, UiPoint point, const BattleControlLayout& layout);
    void cancel(PointerIdentity pointer);
    void reset();

    bool owns(PointerIdentity pointer) const { return pointer_ && *pointer_ == pointer; }

private:
    std::optional<PointerIdentity> pointer_;
    BattleControlId armed_ = BattleControlId::None;
};

#endif // KYS_SRC_BATTLE_SCENE_CONTROLS_H
