#include "UiFlow.h"
#include "Console.h"
#include "ChessApplicationSessionHost.h"
#include "ChessBalance.h"
#include "BattleSceneHades.h"
#include "ChessBattleOverview.h"
#include "ChessGuiSessionAdapter.h"
#include "ChessStandaloneBattle.h"
#include "Font.h"
#include "GameUtil.h"
#include "InputBox.h"
#include "Save.h"
#include "TextBox.h"
#include "TextureManager.h"
#include "strfunc.h"
#include "yaml-cpp/yaml.h"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <format>
#include <functional>
#include <initializer_list>
#include <iostream>
#include <print>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace
{

constexpr int kShowMeTheMoneyGold = 100;

YAML::Node firstNode(const YAML::Node& root, std::initializer_list<const char*> keys)
{
    for (const auto* key : keys)
    {
        if (const auto node = root[key])
        {
            return node;
        }
    }
    return {};
}

bool loadStandaloneTeam(
    const YAML::Node& node,
    std::string_view label,
    std::vector<KysChess::ChessStandaloneBattlePiece>& pieces)
{
    if (!node || !node.IsSequence())
    {
        std::print("【測試】「{}」必須是棋子列表\n", label);
        return false;
    }
    for (const auto& entry : node)
    {
        KysChess::BattlePieceDef piece;
        const auto context = std::format(
            "測試配置{}棋子#{}",
            label,
            pieces.size() + 1);
        if (!KysChess::parseBattlePieceNode(entry, piece, context))
        {
            return false;
        }
        pieces.push_back({
            piece.roleId,
            piece.star,
            piece.weaponId,
            piece.armorId,
        });
        if (entry.IsMap() && entry["開場內力"])
            pieces.back().openingMp = entry["開場內力"].as<int>();
    }
    return true;
}

[[nodiscard]] UiTask<void> runConfiguredChessBattle(
    UiFlow& ui, std::string_view filename = "chess_test.yaml", bool projectileTrial = false)
{
    const std::string path = GameUtil::PATH() + "config/" + std::string(filename);
    YAML::Node config;
    try
    {
        config = YAML::LoadFile(path);
    }
    catch (const YAML::Exception& error)
    {
        std::print("【測試】無法讀取 {}：{}\n", path, error.what());
        co_return;
    }

    KysChess::ChessStandaloneBattleRequest request;
    request.stableBattleId = projectileTrial ? "projectile-art-trial" : "console:test";
    if (!loadStandaloneTeam(firstNode(config, {"我方"}), "我方", request.teams[0].pieces)
        || !loadStandaloneTeam(firstNode(config, {"敵方", "敌方"}), "敵方", request.teams[1].pieces))
    {
        co_return;
    }

    const auto mapNode = firstNode(config, {"戰場ID", "战场ID"});
    const int mapId = mapNode ? mapNode.as<int>(-1) : -1;
    if (mapId >= 0)
    {
        request.mapId = mapId;
    }
    const auto seedNode = firstNode(config, {"隨機種子", "随机种子"});
    const int configuredSeed = seedNode ? seedNode.as<int>(-1) : -1;
    request.rootSeed = configuredSeed >= 0
        ? static_cast<std::uint64_t>(configuredSeed)
        : static_cast<std::uint64_t>(
            std::chrono::high_resolution_clock::now().time_since_epoch().count());
    if (configuredSeed >= 0)
    {
        request.battleSeed = static_cast<std::uint32_t>(configuredSeed);
    }

    if (const auto neigong = firstNode(config, {"內功", "内功"}))
    {
        for (const auto& magicId : neigong)
        {
            request.teams[0].obtainedNeigongIds.insert(magicId.as<int>());
        }
    }

    std::shared_ptr<const KysChess::ChessGameContent> content;
    if (projectileTrial)
    {
        content = KysChess::ChessApplicationSessionHost::instance().contentFor(KysChess::Difficulty::Normal);
        request.options.positionSwapEnabled = false;
    }
    else
    {
        auto& applicationSession = KysChess::applicationChessSession();
        content = applicationSession.sharedContent();
        request.options = applicationSession.state().options;
    }
    std::string error;
    auto standalone = KysChess::ChessStandaloneBattle::prepare(
        std::move(content),
        request,
        error);
    if (!standalone)
    {
        std::print("【測試】無法準備戰鬥：{}\n", error);
        co_return;
    }

    auto session = std::move(*standalone).createSession();
    if (projectileTrial)
    {
        // 共用正式資源預載，完成即開戰；半速只影響此場，不改寫玩家速度設定。
        co_await KysChess::showChessBattleOverview(ui, *session, true);
        std::optional<int> pauseAtFrame;
        if (const auto pause = config["截圖暫停幀"]) pauseAtFrame = pause.as<int>();
        const bool pauseOnDeath = config["死亡暫停"] && config["死亡暫停"].as<bool>();
        BattleSceneHades battle(*session, 2, pauseAtFrame, pauseOnDeath);
        co_await battle.run(ui);
    }
    else
        co_await KysChess::ChessGuiSessionAdapter(*session).runPreparedBattle(ui);
    const bool victory = session->state().lastBattleOutcome
        == KysChess::Battle::BattleOutcome::PlayerVictory;
    std::print("【測試】戰鬥結束，結果：{}\n", victory ? "勝利" : "失敗");
}

}

UiTask<void> Console::runProjectileTrial(UiFlow& ui)
{
    co_await runConfiguredChessBattle(ui, "chess_projectile_test.yaml", true);
}

UiTask<void> Console::run(UiFlow& ui)
{
    std::string code;
    {
        InputBox input("神秘代碼：", 30);
        const int inputResult = co_await ui.run(input);
        if (inputResult >= 0)
        {
            code = input.getText();
        }
        else
        {
            co_return;
        }
    }
    // 捂脸
    code = strfunc::trim(code);
    auto splits = strfunc::splitString(code, " ");
    if (splits.empty())
    {
        splits.push_back("");
    }
    if (code == "showmethemoney")
    {
        KysChess::applicationChessSession().grantUnjournaledCheatMoney(kShowMeTheMoneyGold);
        std::print("金幣增加{}。\n", kShowMeTheMoneyGold);
    }
    else if (splits[0] == "item" || splits[0] == "裝備" || splits[0] == "物品")
    {
        std::print("此代碼會改寫可驗證遊戲狀態，現已停用；請使用獨立測試戰鬥。\n");
    }
    else if (code == "test")
    {
        co_await runConfiguredChessBattle(ui);
    }
    else
    {
        std::print("未知神秘代碼：{}\n", code);
    }
}
