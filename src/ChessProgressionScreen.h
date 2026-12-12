#ifndef KYS_SRC_CHESS_PROGRESSION_SCREEN_H
#define KYS_SRC_CHESS_PROGRESSION_SCREEN_H

#include "ChessGameSession.h"
#include "ChessProgressionPlan.h"
#include "ChessUiStyle.h"
#include "UiFlow.h"
#include "UiScreen.h"

namespace KysChess
{

struct ChessProgressionTagVisual
{
    ChessUiStyle::Icon icon;
    Color tint;
    const char* title;
    const char* summary;
};

inline constexpr Color progressionCurrentIndicatorColor()
{
    // Vivid luminous light-blue circling highlight for the active campaign stage.
    return { 118, 216, 255, 255 };
}

inline ChessProgressionTagVisual progressionRewardTagVisual(ChessProgressionRewardKind kind)
{
    using namespace ChessUiStyle;
    switch (kind)
    {
    case ChessProgressionRewardKind::Equipment:
        return { Icon::TagEquipment, { 226, 218, 200, 255 }, "裝備獎勵", "過關後可自選一件裝備" };
    case ChessProgressionRewardKind::TalentEquipment:
        return { Icon::TagTalentEquipment, gold, "天賦裝備", "觸發天賦專屬的額外裝備獎勵" };
    case ChessProgressionRewardKind::Neigong:
        return { Icon::Book, { 196, 210, 184, 255 }, "內功獎勵", "過關後可習得一門內功心法" };
    case ChessProgressionRewardKind::ForcedBan:
        return { Icon::Ban, { 200, 186, 206, 255 }, "強制封禁", "本關將額外封禁棋池中的角色" };
    case ChessProgressionRewardKind::DivineWeaponShop:
        return { Icon::TagDivineShop, gold, "神兵坊開啟", "本關起開放傳說神兵選購" };
    }
    return { Icon::TagEquipment, ink, "關卡獎勵", "本關附帶特殊獎勵" };
}

inline ChessProgressionTagVisual progressionEnemyArmedTagVisual()
{
    return { ChessUiStyle::Icon::TagEnemyArmed, { 216, 172, 156, 255 }, "敵方持械", "本關敵方棋子攜帶裝備出戰" };
}

std::string progressionEnemyArmedDetail(const ChessProgressionNode& node);

UiTask<void> showChessProgressionScreen(
    UiFlow& ui,
    const ChessGameSession& session,
    int initialNodeId = -1);

}    // namespace KysChess

#endif    // KYS_SRC_CHESS_PROGRESSION_SCREEN_H
