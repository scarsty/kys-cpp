#include "UiFlow.h"
#include "Console.h"
#include "ChessApplicationSessionHost.h"
#include "ChessBalance.h"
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

[[nodiscard]] UiTask<void> runConfiguredChessBattle(UiFlow& ui)
{
    const std::string path = GameUtil::PATH() + "config/chess_test.yaml";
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
    request.stableBattleId = "console:test";
    if (!loadStandaloneTeam(config["我方"], "我方", request.teams[0].pieces)
        || !loadStandaloneTeam(config["敵方"], "敵方", request.teams[1].pieces))
    {
        co_return;
    }

    const auto mapNode = config["戰場ID"];
    const int mapId = mapNode ? mapNode.as<int>(-2) : -1;
    if (mapId < -1)
    {
        std::print("【測試】戰場 ID 必須是非負整數，或以 -1 隨機選擇\n");
        co_return;
    }
    if (mapId >= 0)
    {
        request.mapId = mapId;
    }
    const auto seedNode = config["隨機種子"];
    const int configuredSeed = seedNode ? seedNode.as<int>(-1) : -1;
    request.rootSeed = configuredSeed >= 0
        ? static_cast<std::uint64_t>(configuredSeed)
        : static_cast<std::uint64_t>(
            std::chrono::high_resolution_clock::now().time_since_epoch().count());
    if (configuredSeed >= 0)
    {
        request.battleSeed = static_cast<std::uint32_t>(configuredSeed);
    }

    if (const auto neigong = config["內功"])
    {
        for (const auto& magicId : neigong)
        {
            request.teams[0].obtainedNeigongIds.insert(magicId.as<int>());
        }
    }

    auto& applicationSession = KysChess::applicationChessSession();
    request.options = applicationSession.state().options;
    std::string error;
    auto standalone = KysChess::ChessStandaloneBattle::prepare(
        applicationSession.sharedContent(),
        request,
        error);
    if (!standalone)
    {
        std::print("【測試】無法準備戰鬥：{}\n", error);
        co_return;
    }

    auto session = std::move(*standalone).createSession();
    co_await KysChess::ChessGuiSessionAdapter(*session).runPreparedBattle(ui);
    const bool victory = session->state().lastBattleOutcome
        == KysChess::Battle::BattleOutcome::PlayerVictory;
    std::print("【測試】戰鬥結束，結果：{}\n", victory ? "勝利" : "失敗");
}

}

UiTask<void> Console::run(UiFlow& ui)
{
    std::string code;
    {
        InputBox input("神秘代碼：", 30);
        auto text = co_await ui.run(input);
        if (!text)
        {
            co_return;
        }
        code = std::move(*text);
    }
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
