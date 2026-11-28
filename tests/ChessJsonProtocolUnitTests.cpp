#include "ChessBattlePlanner.h"
#include "ChessGameSessionTestHelpers.h"
#include "ChessJsonProtocol.h"
#include "ChessJsonCodec.h"
#include "ChessReplayJson.h"
#include "ChessRewardRules.h"
#include "ChessSessionCheckpoint.h"
#include "ChessSaveFile.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <glaze/json.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <format>
#include <ranges>
#include <vector>

using namespace KysChess;
using namespace KysChess::Test;

namespace TestProtocolDetail
{

struct ResponseView
{
    glz::raw_json id;
    bool ok{};
    std::optional<glz::raw_json> result;
    std::optional<std::string> error_code;
    std::optional<std::string> error_message;
};

struct ExportView { std::string replay_jsonl; };
struct VerifyRequest
{
    glz::raw_json id = "4";
    std::string method = "verify_replay";
    struct Params { std::string replay_jsonl; } params;
};
struct VerifyView { bool valid{}; };
struct ActionEventView { std::string type; int value{}; };
struct ActionObservationView { std::string phase; bool shop_locked{}; };
struct ActionResultView
{
    bool accepted{};
    std::vector<ActionEventView> events;
    ActionObservationView next_observation;
};
struct TimelineView { std::uint64_t discarded_active_actions{}; std::uint64_t restored_sequence{}; };
struct SaveCheckpointView { ChessSessionCheckpointData checkpoint; };
struct SessionObservationView
{
    std::vector<std::string> operations;
    std::string load_consequence;
};
struct LegalActionCardinalityView
{
    std::string type;
    int minimum_selection{};
    int maximum_selection{};
};
struct ImportSaveParams { std::string slot; ChessSessionCheckpointData checkpoint; };
struct ImportSaveRequest { glz::raw_json id = "8"; std::string method = "import_save"; ImportSaveParams params; };

ResponseView parseResponse(const std::string& json)
{
    constexpr auto options = glz::opts{.error_on_unknown_keys = false};
    ResponseView response;
    REQUIRE_FALSE(glz::read<options>(response, json));
    return response;
}

int substringCount(std::string_view text, std::string_view needle)
{
    int count{};
    for (auto position = text.find(needle);
         position != std::string_view::npos;
         position = text.find(needle, position + needle.size()))
    {
        ++count;
    }
    return count;
}

std::vector<LegalActionCardinalityView> legalActionCardinalities(
    ChessJsonProtocol& protocol,
    int requestId)
{
    const auto typeResponse = parseResponse(protocol.handleLine(std::format(
        R"({{"id":{},"method":"legal_actions","params":{{}}}})",
        requestId)));
    REQUIRE(typeResponse.ok);
    REQUIRE(typeResponse.result);
    std::vector<std::string> legalTypes;
    REQUIRE_FALSE(glz::read_json(legalTypes, typeResponse.result->str));
    std::vector<LegalActionCardinalityView> actions;
    constexpr auto options = glz::opts{.error_on_unknown_keys = false};
    for (int index = 0; index < static_cast<int>(legalTypes.size()); ++index)
    {
        const auto response = parseResponse(protocol.handleLine(std::format(
            R"({{"id":{},"method":"legal_actions","params":{{"action_type":"{}"}}}})",
            requestId + index + 1,
            legalTypes[index])));
        REQUIRE(response.ok);
        REQUIRE(response.result);
        LegalActionCardinalityView action;
        REQUIRE_FALSE(glz::read<options>(action, response.result->str));
        actions.push_back(std::move(action));
    }
    return actions;
}

const LegalActionCardinalityView& requireLegalAction(
    const std::vector<LegalActionCardinalityView>& actions,
    std::string_view type)
{
    const auto found = std::ranges::find(actions, type, &LegalActionCardinalityView::type);
    REQUIRE(found != actions.end());
    return *found;
}

}

using namespace TestProtocolDetail;

TEST_CASE("autosave records only completed campaign and challenge reward flows",
          "[chess][protocol][autosave]")
{
    const bool challenge = GENERATE(false, true);
    const bool batch = GENERATE(false, true);
    ChessGameContentData data;
    data.difficulty = Difficulty::Normal;
    data.balance.initialMoney = 100;
    data.balance.shopSlotCount = 1;
    data.balance.minBattleSize = 1;
    data.balance.totalFights = 2;
    data.balance.enemyTable = {{{2, 1}}};
    data.balance.playerEquipmentRewards = {{1, 1, 1}};
    data.balance.banUnlocks = {{.afterFight = 1, .slots = 1, .maxTier = 1}};
    for (auto& row : data.balance.shopWeights) row = {100, 0, 0, 0, 0};
    ChessRoleDefinition ally;
    ally.ID = 10;
    ally.Name = "存檔測試棋子";
    ally.Cost = 1;
    ally.MaxHP = 10000;
    ally.Attack = 10000;
    enableFastTestBattle(data, ally);
    data.roles.emplace(ally.ID, ally);
    auto enemy = ally;
    enemy.ID = 20;
    enemy.Cost = 2;
    enemy.MaxHP = 1;
    enemy.Attack = 1;
    data.roles.emplace(enemy.ID, enemy);
    data.poolRoleIds = {ally.ID, enemy.ID};
    data.items.emplace(500, ChessItemDefinition{.id = 500, .equipType = 0, .name = "存檔測試裝備"});
    data.equipment.push_back({500, 1, 0});
    BalanceConfig::ChallengeDef expedition;
    expedition.name = "存檔測試遠征";
    expedition.enemies = {{enemy.ID, 1}};
    expedition.rewards = {{BalanceConfig::ChallengeRewardType::GetPiece, 1}};
    data.balance.challenges.push_back(std::move(expedition));
    addCampaignTestMaps(data);
    const auto content = std::make_shared<const ChessGameContent>(std::move(data));

    struct AutosaveFile
    {
        std::filesystem::path path = std::filesystem::temp_directory_path()
            / std::format("kys-autosave-{}.json",
                std::chrono::steady_clock::now().time_since_epoch().count());
        ~AutosaveFile()
        {
            std::error_code ignored;
            std::filesystem::remove(path, ignored);
        }
    } file;
    ChessJsonProtocol protocol(content, {.autosaveFile = file.path});
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":1,"method":"new","params":{"difficulty":"normal","seed":"0x0000000000000021"}})")).ok);
    CHECK_FALSE(std::filesystem::exists(file.path));
    auto submit = [&](const ChessAction& action) {
        const auto json = serializeChessActionJson(action);
        const auto request = batch
            ? std::format(R"({{"id":2,"method":"act_batch","params":{{"actions":[{}]}}}})", json)
            : std::format(R"({{"id":2,"method":"act","params":{{"action":{}}}}})", json);
        const auto response = protocol.handleLine(request);
        INFO(response);
        REQUIRE(parseResponse(response).ok);
        REQUIRE(response.contains(R"("accepted":true)"));
    };
    submit(buySlot(0));
    ChessAction deploy;
    deploy.type = ChessActionType::SetDeployment;
    deploy.chessInstanceIds = {protocol.session()->state().roster.begin()->first};
    submit(deploy);
    CHECK_FALSE(std::filesystem::exists(file.path));
    ChessAction prepare;
    prepare.type = challenge ? ChessActionType::StartChallenge : ChessActionType::PrepareBattle;
    prepare.challengeName = "存檔測試遠征";
    submit(prepare);
    CHECK_FALSE(std::filesystem::exists(file.path));
    ChessAction start;
    start.type = ChessActionType::StartBattle;
    submit(start);
    REQUIRE(protocol.session()->state().lastBattleOutcome == Battle::BattleOutcome::PlayerVictory);
    REQUIRE(protocol.session()->state().phase == ChessSessionPhase::RewardChoice);
    CHECK_FALSE(std::filesystem::exists(file.path));
    int rewardCount{};
    while (protocol.session()->state().phase == ChessSessionPhase::RewardChoice)
    {
        CHECK_FALSE(std::filesystem::exists(file.path));
        const auto& pending = protocol.session()->state().pendingRewards.front();
        ChessAction reward;
        reward.type = pending.kind == ChessRewardKind::ForcedBan
            ? ChessActionType::SkipForcedBans : ChessActionType::ChooseReward;
        if (reward.type == ChessActionType::ChooseReward) reward.rewardId = pending.options.front().id;
        submit(reward);
        ++rewardCount;
    }
    CHECK(rewardCount == 2);
    REQUIRE(protocol.session()->state().phase == ChessSessionPhase::Management);
    auto saved = readChessCheckpointFile(file.path);
    REQUIRE(saved);
    CHECK(saved->state == protocol.session()->state());
    const auto revision = saved->saveRevision;
    ChessAction lock;
    lock.type = ChessActionType::SetShopLocked;
    lock.value = true;
    submit(lock);
    saved = readChessCheckpointFile(file.path);
    REQUIRE(saved);
    CHECK(saved->saveRevision == revision);
    CHECK_FALSE(saved->state.shopLocked);

    ChessJsonProtocol resumed(content, {.autosaveFile = file.path});
    REQUIRE(parseResponse(resumed.handleLine(
        R"({"id":3,"method":"resume_game","params":{}})")).ok);
    CHECK(resumed.session()->state() == saved->state);
    REQUIRE(parseResponse(resumed.handleLine(
        R"({"id":4,"method":"save_game","params":{"slot":"manual"}})")).ok);
    REQUIRE(parseResponse(resumed.handleLine(
        R"({"id":5,"method":"load_game","params":{"slot":"manual"}})")).ok);
    saved = readChessCheckpointFile(file.path);
    REQUIRE(saved);
    CHECK(saved->saveRevision == revision);

    // 重複遠征及投降沒有待領獎勵，戰鬥結束便可存檔。
    submit(prepare);
    if (!challenge) start.surrenderFrame = 0;
    submit(start);
    REQUIRE(protocol.session()->state().phase == ChessSessionPhase::Management);
    saved = readChessCheckpointFile(file.path);
    REQUIRE(saved);
    CHECK(saved->saveRevision > revision);
    CHECK(saved->state == protocol.session()->state());
}

TEST_CASE("JSON protocol preserves request identifiers and session state", "[chess][protocol]")
{
    ChessJsonProtocol protocol(managementContent());
    const auto created = parseResponse(protocol.handleLine(
        R"({"id":"request-1","method":"new","params":{"difficulty":"normal","seed":"0x0000000000003039"}})"));

    REQUIRE(created.ok);
    CHECK(created.id.str == R"("request-1")");
    REQUIRE(protocol.session());
    const auto stateHash = protocol.session()->observe().stateHash;

    const auto observed = parseResponse(protocol.handleLine(
        R"({"id":42,"method":"observe","params":{"detail":"full"}})"));
    CHECK(observed.ok);
    CHECK(observed.id.str == "42");
    REQUIRE(observed.result);
    CHECK(observed.result->str.contains("\"free_shop_refresh_available\""));
    CHECK(observed.result->str.contains("\"free_shop_refresh_granted_fight\""));
    CHECK(observed.result->str.contains("\"interest_gold\""));
    CHECK(observed.result->str.contains("\"maximum_interest_gold\""));
    CHECK(observed.result->str.contains("\"total_campaign_rounds\":28"));
    CHECK(observed.result->str.contains("\"boss_interval\":4"));
    CHECK(observed.result->str.contains("\"forced_bans_enabled\":false"));
    CHECK(observed.result->str.contains("\"projected_victory_income\""));
    CHECK(observed.result->str.contains("\"current_ban_count\""));
    CHECK(observed.result->str.contains("\"maximum_ban_count\""));
    CHECK(observed.result->str.contains("\"remaining_ban_capacity\""));
    CHECK(observed.result->str.contains("禁棋只影響之後生成或刷新的商店"));
    CHECK(observed.result->str.contains("\"relevant_roles\""));
    CHECK(observed.result->str.contains("\"name\""));
    CHECK(observed.result->str.contains("\"base_stats\""));
    CHECK(observed.result->str.contains("\"abilities\""));
    CHECK(observed.result->str.contains("\"combos\":[]"));
    CHECK_FALSE(observed.result->str.contains("strategist"));
    SessionObservationView sessionObservation;
    constexpr auto options = glz::opts{.error_on_unknown_keys = false};
    REQUIRE_FALSE(glz::read<options>(sessionObservation, observed.result->str));
    for (const auto* operation : {
             "inspect_shop_slot",
             "inspect_shop",
             "get_shop_odds",
             "inspect_chess_instance",
             "inspect_bans",
             "inspect_save",
             "load_game",
             "export_save_file",
             "import_save_file",
         })
    {
        CAPTURE(operation);
        CHECK(std::ranges::contains(sessionObservation.operations, std::string(operation)));
    }
    CHECK_FALSE(std::ranges::contains(sessionObservation.operations, std::string("verify_replay")));
    CHECK(sessionObservation.load_consequence.contains("替換目前遊戲狀態"));
    CHECK(sessionObservation.load_consequence.contains("亂數"));
    CHECK(sessionObservation.load_consequence.contains("完整重播紀錄"));
    CHECK(sessionObservation.load_consequence.contains("捨棄"));
    CHECK(sessionObservation.load_consequence.contains("保留存檔目錄"));
    const auto compactObserved = parseResponse(protocol.handleLine(
        R"({"id":43,"method":"observe","params":{}})"));
    REQUIRE(compactObserved.ok);
    REQUIRE(compactObserved.result);
    CHECK(compactObserved.result->str.starts_with("{\"game_state\":"));
    CHECK_FALSE(compactObserved.result->str.contains("\"save_slots\""));
    CHECK_FALSE(compactObserved.result->str.contains("\"operations\""));
    CHECK_FALSE(compactObserved.result->str.contains("\"load_consequence\""));
    CHECK(protocol.session()->observe().stateHash == stateHash);
}

TEST_CASE("JSON protocol role compact projection removes repeated static metadata",
          "[chess][protocol][inspect][role]")
{
    const auto content = syntheticContent();
    REQUIRE(content);
    ChessJsonProtocol protocol(content);
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":1,"method":"new","params":{"difficulty":"normal","seed":"0x0000000000000042"}})")).ok);

    const auto compact = parseResponse(protocol.handleLine(
        R"({"id":2,"method":"inspect_role","params":{"role_id":10}})"));
    REQUIRE(compact.ok);
    REQUIRE(compact.result);
    CHECK(compact.result->str.contains("\"power\":"));
    CHECK_FALSE(compact.result->str.contains("\"power_by_star\""));
    CHECK_FALSE(compact.result->str.contains("\"geometry\""));
    CHECK_FALSE(compact.result->str.contains("\"effect_note\""));

    const auto full = parseResponse(protocol.handleLine(
        R"({"id":3,"method":"inspect_role","params":{"role_id":10,"detail":"full"}})"));
    REQUIRE(full.ok);
    REQUIRE(full.result);
    CHECK(full.result->str.contains("\"power_by_star\""));
    CHECK(full.result->str.contains("\"geometry\""));
    CHECK(full.result->str.contains("\"effect_note\""));
}

TEST_CASE("JSON protocol role detail selects the contained effect-description style",
          "[chess][protocol][inspect][role][effects]")
{
    const auto content = syntheticContent();
    REQUIRE(content);
    ChessJsonProtocol protocol(content);
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":1,"method":"new","params":{"difficulty":"normal","seed":"0x0000000000000042"}})")).ok);

    // 簡述與完整說明只差執行細節字樣；平衡數值會變，不鎖特定文字。
    const auto compact = parseResponse(protocol.handleLine(
        R"({"id":2,"method":"inspect_role","params":{"role_id":69,"detail":"compact"}})"));
    REQUIRE(compact.ok);
    REQUIRE(compact.result);
    CHECK(compact.result->str.contains("出招："));
    CHECK_FALSE(compact.result->str.contains("此來源獨立累積層數"));

    const auto full = parseResponse(protocol.handleLine(
        R"({"id":3,"method":"inspect_role","params":{"role_id":69,"detail":"full"}})"));
    REQUIRE(full.ok);
    REQUIRE(full.result);
    CHECK(full.result->str.contains("此來源獨立累積層數"));
}

TEST_CASE("JSON protocol inspects authoritative challenge stars and equipment",
          "[chess][protocol][challenge][actual-config]")
{
    const auto content = syntheticContent();
    REQUIRE(content);
    ChessJsonProtocol protocol(content);
    const auto created = parseResponse(protocol.handleLine(
        R"({"id":1,"method":"new","params":{"difficulty":"normal","seed":"0x000000000000000e","detail":"full"}})"));
    REQUIRE(created.ok);
    REQUIRE(created.result);
    // 進度與禁棋欄位如實反映設定值，不鎖特定平衡數字。
    CHECK(created.result->str.contains(
        "\"total_campaign_rounds\":" + std::to_string(content->balance().totalFights)));
    CHECK(created.result->str.contains(std::string("\"forced_bans_enabled\":")
        + (content->balance().banUnlocks.empty() ? "false" : "true")));

    const auto challenge = std::ranges::find_if(
        content->balance().challenges,
        [](const auto& candidate) { return candidate.name == "倚天屠龍"; });
    REQUIRE(challenge != content->balance().challenges.end());
    const auto enemyCount = challenge->enemies.size();
    const auto starThreeCount = static_cast<std::size_t>(std::ranges::count(
        challenge->enemies, 3, &BattlePieceDef::star));
    const auto weaponCount = static_cast<std::size_t>(std::ranges::count_if(
        challenge->enemies, [](const auto& enemy) { return enemy.weaponId >= 0; }));
    const auto armorCount = static_cast<std::size_t>(std::ranges::count_if(
        challenge->enemies, [](const auto& enemy) { return enemy.armorId >= 0; }));

    const auto inspected = parseResponse(protocol.handleLine(
        R"({"id":2,"method":"inspect_challenge","params":{"challenge_name":"倚天屠龍"}})"));

    REQUIRE(inspected.ok);
    REQUIRE(inspected.result);
    CHECK(inspected.result->str.contains("\"enemy_count\":" + std::to_string(enemyCount)));
    CHECK(substringCount(inspected.result->str, "\"star\":3") == starThreeCount);
    CHECK(substringCount(inspected.result->str, "\"weapon\":{") == weaponCount);
    CHECK(substringCount(inspected.result->str, "\"armor\":{") == armorCount);

    const auto easyContent = syntheticContent(Difficulty::Easy);
    REQUIRE(easyContent);
    ChessJsonProtocol easyProtocol(easyContent);
    const auto easy = parseResponse(easyProtocol.handleLine(
        R"({"id":3,"method":"new","params":{"difficulty":"easy","seed":"0x000000000000000e","detail":"full"}})"));
    REQUIRE(easy.ok);
    REQUIRE(easy.result);
    CHECK(easy.result->str.contains(
        "\"total_campaign_rounds\":" + std::to_string(easyContent->balance().totalFights)));
    CHECK(easy.result->str.contains(std::string("\"forced_bans_enabled\":")
        + (easyContent->balance().banUnlocks.empty() ? "false" : "true")));
}

TEST_CASE("JSON protocol prepared battle inspection layers positioning and metadata",
          "[chess][protocol][inspect][prepared]")
{
    ChessJsonProtocol protocol(configuredMapChoiceContent());
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":1,"method":"new","params":{"difficulty":"normal","seed":"0x000000000000000f"}})")).ok);
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":2,"method":"act","params":{"action":{"type":"buy_shop_slot","slot":0}}})")).ok);
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":3,"method":"act","params":{"action":{"type":"buy_shop_slot","slot":1}}})")).ok);
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":4,"method":"act","params":{"action":{"type":"buy_shop_slot","slot":2}}})")).ok);
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":5,"method":"act","params":{"action":{"type":"set_deployment","chess_instance_ids":[4]}}})")).ok);
    auto* session = const_cast<ChessGameSession*>(protocol.session());
    REQUIRE(session);
    auto checkpoint = ChessSessionCheckpoint::capture(*session, 1);
    checkpoint.state.equipmentInventory.emplace(1, ChessEquipmentInstance{1, 500, 4});
    checkpoint.state.roster.at(4).weaponInstanceId = 1;
    checkpoint.state.nextEquipmentInstanceId = 2;
    REQUIRE(checkpoint.restore(*session) == ChessCheckpointError::None);
    const auto prepared = parseResponse(protocol.handleLine(
        R"({"id":6,"method":"act","params":{"detail":"compact","action":{"type":"prepare_battle"}}})"));

    REQUIRE(prepared.ok);
    REQUIRE(prepared.result);
    CHECK(prepared.result->str.contains("\"metadata_scope\":\"omitted_compact\""));
    CHECK_FALSE(prepared.result->str.contains("\"preview_stats\""));
    CHECK_FALSE(prepared.result->str.contains("\"stats_note\""));
    CHECK_FALSE(prepared.result->str.contains("\"abilities\""));

    REQUIRE(session->state().preparedBattle);
    REQUIRE(session->state().preparedBattle->chosenMapId < 0);
    const auto beforeInspection = session->observe().stateHash;
    for (const auto params : {R"({})", R"({"detail":"compact"})",
                             R"({"detail":"full"})", R"({"include_board":true})"})
    {
        const auto pending = parseResponse(protocol.handleLine(std::format(
            R"({{"id":7,"method":"inspect_prepared_battle","params":{}}})", params)));
        CHECK_FALSE(pending.ok);
        CHECK(pending.error_code == "map_selection_required");
        REQUIRE(pending.error_message);
        CHECK(pending.error_message->contains("choose_map"));
        CHECK(session->observe().stateHash == beforeInspection);
    }
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":7,"method":"act","params":{"action":{"type":"choose_map","map_id":6}}})")).ok);
    const auto summary = parseResponse(protocol.handleLine(
        R"({"id":8,"method":"inspect_prepared_battle","params":{}})"));
    const auto compact = parseResponse(protocol.handleLine(
        R"({"id":9,"method":"inspect_prepared_battle","params":{"detail":"compact"}})"));
    const auto full = parseResponse(protocol.handleLine(
        R"({"id":10,"method":"inspect_prepared_battle","params":{"detail":"full"}})"));
    const auto withBoard = parseResponse(protocol.handleLine(
        R"({"id":11,"method":"inspect_prepared_battle","params":{"include_board":true}})"));

    REQUIRE(summary.ok);
    REQUIRE(summary.result);
    CHECK(summary.result->str.contains("\"chosen_map_name\""));
    CHECK_FALSE(summary.result->str.contains("\"board\""));
    REQUIRE(withBoard.ok);
    REQUIRE(withBoard.result);
    CHECK(withBoard.result->str.contains("\"board\""));
    CHECK(summary.result->str.contains("\"unit_id\""));
    CHECK(summary.result->str.contains("\"name\":\"選圖測試棋子\""));
    CHECK(summary.result->str.contains("\"team\":\"我方\""));
    CHECK(summary.result->str.contains("\"star\":2"));
    CHECK(summary.result->str.contains("\"x\":"));
    CHECK(summary.result->str.contains("\"y\":"));
    for (const auto* omitted : {
             "\"battle_id\"",
             "\"metadata_scope\"",
             "\"map_candidates\"",
             "\"chosen_map_id\"",
             "\"coordinate_system\"",
             "\"battle_seed\"",
             "\"chess_instance_id\"",
             "\"role_id\"",
             "\"weapon\"",
             "\"armor\"",
             "\"ally_synergies\"",
             "\"enemy_synergies\"",
             "\"preview_stats\"",
             "\"abilities\"",
         })
    {
        CAPTURE(omitted);
        CHECK_FALSE(summary.result->str.contains(omitted));
    }

    REQUIRE(compact.ok);
    REQUIRE(compact.result);
    CHECK(compact.result->str.contains("\"weapon\":\"配置選圖劍\""));
    CHECK(compact.result->str.contains(
        "\"ally_synergies\":[{\"name\":\"配置選圖羈絆\",\"physical_count\":1,\"effective_count\":2,"));
    CHECK(compact.result->str.contains("\"enemy_synergies\":[]"));
    CHECK_FALSE(compact.result->str.contains("\"thresholds\""));
    CHECK_FALSE(compact.result->str.contains("\"contributions\""));
    CHECK_FALSE(compact.result->str.contains("\"preview_stats\""));
    CHECK_FALSE(compact.result->str.contains("\"abilities\""));

    REQUIRE(full.ok);
    REQUIRE(full.result);
    CHECK(full.result->str.contains("\"metadata_scope\":\"complete\""));
    CHECK(full.result->str.contains("\"role_id\":10"));
    CHECK(full.result->str.contains("\"weapon\":\"配置選圖劍\""));
    CHECK(full.result->str.contains("\"preview_stats\""));
    CHECK(full.result->str.contains("\"abilities\""));
    CHECK(full.result->str.contains("\"thresholds\""));
    CHECK(full.result->str.contains("\"contributions\""));

    const auto invalid = parseResponse(protocol.handleLine(
        R"({"id":11,"method":"inspect_prepared_battle","params":{"detail":"verbose"}})"));
    CHECK_FALSE(invalid.ok);
    CHECK(invalid.error_code == "invalid_params");
}

TEST_CASE("JSON protocol compact observation stays lean for a developed roster",
          "[chess][protocol][compact][size]")
{
    const auto content = syntheticContent();
    REQUIRE(content);
    ChessJsonProtocol protocol(content);
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":1,"method":"new","params":{"difficulty":"normal","seed":"0x0000000000000017"}})")).ok);
    auto* session = const_cast<ChessGameSession*>(protocol.session());
    REQUIRE(session);
    auto checkpoint = ChessSessionCheckpoint::capture(*session, 1);
    checkpoint.state.roster.clear();
    int instanceId = 1;
    for (const int roleId : content->poolRoleIds() | std::views::take(9))
    {
        checkpoint.state.roster.emplace(
            instanceId,
            ChessSessionPiece{instanceId, roleId, 3, true});
        checkpoint.state.formationSlots[instanceId - 1] = instanceId;
        ++instanceId;
    }
    checkpoint.state.nextChessInstanceId = instanceId;
    REQUIRE(checkpoint.restore(*session) == ChessCheckpointError::None);

    const auto compact = parseResponse(protocol.handleLine(
        R"({"id":2,"method":"observe","params":{"detail":"compact"}})"));
    const auto full = parseResponse(protocol.handleLine(
        R"({"id":3,"method":"observe","params":{"detail":"full"}})"));

    REQUIRE(compact.ok);
    REQUIRE(compact.result);
    REQUIRE(full.ok);
    REQUIRE(full.result);
    CHECK(compact.result->str.size() < 12000);
    CHECK(compact.result->str.size() * 3 < full.result->str.size());
    for (const auto* omitted : {
             "\"current_stats\"",
             "\"count_explanation\"",
             "\"contributions\"",
             "\"thresholds\"",
             "\"relevant_roles\"",
             "\"base_stats\"",
             "\"abilities\"",
         })
    {
        CAPTURE(omitted);
        CHECK_FALSE(compact.result->str.contains(omitted));
    }
    CHECK(compact.result->str.contains("\"legal_action_types\""));
}

TEST_CASE("JSON protocol emits semantic merge and enemy-reroll events", "[chess][protocol][events]")
{
    ChessJsonProtocol protocol(managementContent());
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":1,"method":"new","params":{"difficulty":"normal","seed":"0x000000000000000b"}})")).ok);
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":2,"method":"act","params":{"action":{"type":"buy_shop_slot","slot":0}}})")).ok);
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":3,"method":"act","params":{"action":{"type":"buy_shop_slot","slot":1}}})")).ok);
    const auto merged = parseResponse(protocol.handleLine(
        R"({"id":4,"method":"act","params":{"detail":"full","action":{"type":"buy_shop_slot","slot":2}}})"));
    REQUIRE(merged.ok);
    REQUIRE(merged.result);
    CHECK(merged.result->str.contains("\"type\":\"chess_merged\""));
    CHECK(merged.result->str.contains("\"role_id\":10"));
    CHECK(merged.result->str.contains("\"role_name\":\"測試棋子\""));
    CHECK(merged.result->str.contains("\"consumed_instance_ids\":[1,2,3]"));
    CHECK(merged.result->str.contains("\"new_instance_id\":4"));
    CHECK(merged.result->str.contains("\"result_star\":2"));

    const auto rerolled = parseResponse(protocol.handleLine(
        R"({"id":5,"method":"act","params":{"detail":"full","action":{"type":"reroll_enemy_seed"}}})"));
    REQUIRE(rerolled.ok);
    REQUIRE(rerolled.result);
    CHECK(rerolled.result->str.contains("\"type\":\"enemy_plan_rerolled\""));
    CHECK(rerolled.result->str.contains("\"cost\":3"));
    CHECK(rerolled.result->str.contains("\"previous_enemy_plan_key\":\"0x"));
    CHECK(rerolled.result->str.contains("\"new_enemy_plan_key\":\"0x"));
    CHECK(rerolled.result->str.contains("重新生成敵方陣容"));
}

TEST_CASE("JSON protocol keeps compact forced-ban and rejected-action responses focused",
          "[chess][protocol][compact][reward]")
{
    const auto content = managementContent();
    ChessJsonProtocol protocol(content);
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":1,"method":"new","params":{"difficulty":"normal","seed":"0x000000000000000d"}})")).ok);
    auto* session = const_cast<ChessGameSession*>(protocol.session());
    REQUIRE(session);
    auto checkpoint = ChessSessionCheckpoint::capture(*session, 1);
    std::vector<ChessSemanticEvent> setupEvents;
    ChessRewardRules::enqueueForcedBan(checkpoint.state, *content, 1, 1, setupEvents);
    REQUIRE(checkpoint.restore(*session) == ChessCheckpointError::None);

    const auto compact = parseResponse(protocol.handleLine(
        R"({"id":2,"method":"observe","params":{"detail":"compact"}})"));
    REQUIRE(compact.ok);
    REQUIRE(compact.result);
    const auto pendingStart = compact.result->str.find("\"pending_reward\":{");
    REQUIRE(pendingStart != std::string::npos);
    const auto pendingJson = compact.result->str.substr(pendingStart);
    CHECK(pendingJson.contains("\"kind\":\"禁棋\""));
    CHECK(pendingJson.contains("\"option_count\":1"));
    CHECK(pendingJson.contains("\"option_count_description\""));
    CHECK(pendingJson.contains("\"maximum_selections\":1"));
    CHECK(pendingJson.contains("\"remaining_selections\":1"));
    CHECK(pendingJson.contains("\"selection_optional\":true"));
    CHECK(pendingJson.contains("強制先完成禁棋決策"));
    CHECK(pendingJson.contains("\"eligible_tiers\":[1]"));
    CHECK_FALSE(pendingJson.contains("\"options\""));

    const auto legal = legalActionCardinalities(protocol, 20);
    const auto& ban = requireLegalAction(legal, "add_ban");
    CHECK(ban.minimum_selection == 1);
    CHECK(ban.maximum_selection == 1);
    const auto& skip = requireLegalAction(legal, "skip_forced_bans");
    CHECK(skip.minimum_selection == 0);
    CHECK(skip.maximum_selection == 0);

    const auto rejected = parseResponse(protocol.handleLine(
        R"({"id":3,"method":"act","params":{"detail":"compact","action":{"type":"buy_shop_slot","slot":0}}})"));
    REQUIRE(rejected.ok);
    REQUIRE(rejected.result);
    CHECK(rejected.result->str.contains("\"accepted\":false"));
    CHECK(rejected.result->str.contains("\"error_code\":\"wrong_phase\""));
    CHECK(rejected.result->str.contains("\"phase\":\"RewardChoice\""));
    CHECK(rejected.result->str.contains("\"legal_action_types\":[\"add_ban\",\"skip_forced_bans\"]"));
    CHECK(rejected.result->str.contains("\"state_hash\""));
    CHECK_FALSE(rejected.result->str.contains("\"shop\""));
    CHECK_FALSE(rejected.result->str.contains("\"pending_reward\""));
    CHECK_FALSE(rejected.result->str.contains("\"replay_sequence\""));

    const auto fullRejected = parseResponse(protocol.handleLine(
        R"({"id":4,"method":"act","params":{"detail":"full","action":{"type":"buy_shop_slot","slot":0}}})"));
    REQUIRE(fullRejected.ok);
    REQUIRE(fullRejected.result);
    CHECK(fullRejected.result->str.contains("\"pending_reward\""));
    CHECK(fullRejected.result->str.contains("\"options\""));
}

TEST_CASE("JSON protocol distinguishes omitted equipment metadata and assigned candidates",
          "[chess][protocol][equipment]")
{
    auto data = ChessGameContentData{};
    data.difficulty = Difficulty::Normal;
    data.balance.initialMoney = 10;
    data.balance.shopSlotCount = 1;
    for (auto& row : data.balance.shopWeights) row = {100, 0, 0, 0, 0};
    ChessRoleDefinition role;
    role.ID = 10;
    role.Name = "裝備測試棋子";
    role.Cost = 1;
    data.roles.emplace(role.ID, role);
    data.poolRoleIds = {role.ID};
    data.items.emplace(100, ChessItemDefinition{100, -1, 0, 1, 0, 10, 0, 0, 0, 0, 0, 0, 0, "已裝備之劍"});
    data.items.emplace(200, ChessItemDefinition{200, -1, 0, 1, 0, 20, 0, 0, 0, 0, 0, 0, 0, "未分配之劍"});
    EquipmentDef assignedEquipment{100, 1, 0};
    assignedEquipment.managementRules = {CountsAsComboRule{"裝備羈絆"}};
    data.equipment = {assignedEquipment, {200, 2, 0}};
    ComboDef combo;
    combo.id = 0;
    combo.name = "裝備羈絆";
    combo.memberRoleIds = {10};
    combo.thresholds.push_back({2, "雙人", {}});
    data.combos.push_back(std::move(combo));
    auto content = std::make_shared<const ChessGameContent>(std::move(data));
    ChessJsonProtocol protocol(content);
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":1,"method":"new","params":{"difficulty":"normal","seed":"0x000000000000000c"}})")).ok);
    auto* session = const_cast<ChessGameSession*>(protocol.session());
    REQUIRE(session);
    auto checkpoint = ChessSessionCheckpoint::capture(*session, 1);
    checkpoint.state.roster.clear();
    checkpoint.state.roster.emplace(1, ChessSessionPiece{1, 10, 1, true, 1});
    checkpoint.state.formationSlots[0] = 1;
    checkpoint.state.equipmentInventory.clear();
    checkpoint.state.equipmentInventory.emplace(1, ChessEquipmentInstance{1, 100, 1});
    checkpoint.state.equipmentInventory.emplace(2, ChessEquipmentInstance{2, 200, -1});
    checkpoint.state.nextChessInstanceId = 2;
    checkpoint.state.nextEquipmentInstanceId = 3;
    REQUIRE(checkpoint.restore(*session) == ChessCheckpointError::None);

    const auto compact = parseResponse(protocol.handleLine(
        R"({"id":2,"method":"observe","params":{"detail":"compact"}})"));
    REQUIRE(compact.ok);
    REQUIRE(compact.result);
    CHECK(compact.result->str.contains("\"name\":\"已裝備之劍\""));
    CHECK_FALSE(compact.result->str.contains("\"equipment_metadata_scope\""));
    CHECK_FALSE(compact.result->str.contains("\"current_stats\""));
    CHECK_FALSE(compact.result->str.contains("\"current_stats_note\""));
    CHECK_FALSE(compact.result->str.contains("\"base_stat_effects\""));
    CHECK_FALSE(compact.result->str.contains("\"special_effects\""));

    const auto legal = parseResponse(protocol.handleLine(
        R"({"id":3,"method":"legal_actions","params":{"action_type":"equip"}})"));
    REQUIRE(legal.ok);
    REQUIRE(legal.result);
    const auto equipStart = legal.result->str.find("\"type\":\"equip\"");
    REQUIRE(equipStart != std::string::npos);
    const auto equipJson = legal.result->str.substr(equipStart);
    const auto unassignedPosition = equipJson.find("\"id\":2");
    const auto assignedPosition = equipJson.find("\"id\":1");
    REQUIRE(unassignedPosition != std::string::npos);
    REQUIRE(assignedPosition != std::string::npos);
    CHECK(unassignedPosition < assignedPosition);
    CHECK(equipJson.contains("\"assigned_chess_instance_id\":-1"));
    CHECK(equipJson.contains("\"assigned_chess_instance_id\":1"));
    CHECK(equipJson.contains("\"assigned_to\":\"裝備測試棋子（棋子實例 1）\""));
    CHECK(equipJson.contains("\"example\":{\"type\":\"equip\",\"equipment_instance_id\":2"));

    auto assignedOnly = ChessSessionCheckpoint::capture(*session, 2);
    assignedOnly.state.roster.emplace(2, ChessSessionPiece{2, 10, 1});
    assignedOnly.state.equipmentInventory.erase(2);
    assignedOnly.state.nextChessInstanceId = 3;
    REQUIRE(assignedOnly.restore(*session) == ChessCheckpointError::None);
    const auto reassignmentLegal = parseResponse(protocol.handleLine(
        R"({"id":4,"method":"legal_actions","params":{"action_type":"equip"}})"));
    REQUIRE(reassignmentLegal.ok);
    REQUIRE(reassignmentLegal.result);
    const auto reassignmentStart = reassignmentLegal.result->str.find("\"type\":\"equip\"");
    REQUIRE(reassignmentStart != std::string::npos);
    const auto reassignmentJson = reassignmentLegal.result->str.substr(reassignmentStart);
    CHECK(reassignmentJson.contains(
        "\"example\":{\"type\":\"equip\",\"equipment_instance_id\":1,\"target_chess_instance_id\":2}"));
    CHECK(reassignmentJson.contains(
        "\"example_note\":\"範例會把目前已裝備的項目移給另一名棋子\""));

    const auto equipmentInfo = parseResponse(protocol.handleLine(
        R"({"id":5,"method":"inspect_equipment","params":{"item_id":100}})"));
    REQUIRE(equipmentInfo.ok);
    REQUIRE(equipmentInfo.result);
    CHECK(equipmentInfo.result->str.contains("\"counts_as_combos\":[\"裝備羈絆\"]"));
    CHECK_FALSE(equipmentInfo.result->str.contains("\"combo_counting_note\""));

    const auto comboInfo = parseResponse(protocol.handleLine(
        R"({"id":6,"method":"inspect_combo","params":{"combo_name":"裝備羈絆"}})"));
    REQUIRE(comboInfo.ok);
    REQUIRE(comboInfo.result);
    CHECK(comboInfo.result->str.contains("\"physical_count\":1"));
    CHECK(comboInfo.result->str.contains("\"effective_count\":1"));
    CHECK(comboInfo.result->str.contains("\"natural_member\":true"));
    CHECK(comboInfo.result->str.contains("\"equipment_sources\":[{\"id\":100,\"name\":\"已裝備之劍\"}]"));
    CHECK_FALSE(comboInfo.result->str.contains("不重複加點"));

    const auto fullComboInfo = parseResponse(protocol.handleLine(
        R"({"id":7,"method":"inspect_combo","params":{"combo_name":"裝備羈絆","detail":"full"}})"));
    REQUIRE(fullComboInfo.ok);
    REQUIRE(fullComboInfo.result);
    CHECK(fullComboInfo.result->str.contains("不重複加點"));
}

TEST_CASE("JSON protocol groups large equipment choices without filtering mechanics",
          "[chess][protocol][reward][equipment]")
{
    ChessGameContentData data;
    data.difficulty = Difficulty::Normal;
    ChessRoleDefinition role;
    role.ID = 10;
    role.Name = "獎勵棋子";
    role.Cost = 1;
    data.roles.emplace(role.ID, role);
    data.poolRoleIds = {role.ID};
    for (int index = 0; index < 13; ++index)
    {
        const int itemId = 100 + index;
        const int tier = index < 7 ? 1 : 2;
        const int type = index % 2;
        data.items.emplace(itemId, ChessItemDefinition{
            itemId,
            -1,
            type,
            1,
            0,
            index + 1,
            0,
            0,
            0,
            0,
            0,
            0,
            0,
            std::format("獎勵裝備{}", index),
        });
        data.equipment.push_back({itemId, tier, type});
    }
    auto content = std::make_shared<const ChessGameContent>(std::move(data));
    ChessJsonProtocol protocol(content);
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":1,"method":"new","params":{"difficulty":"normal","seed":"0x0000000000000010"}})")).ok);
    auto* session = const_cast<ChessGameSession*>(protocol.session());
    REQUIRE(session);
    auto checkpoint = ChessSessionCheckpoint::capture(*session, 1);
    ChessPendingReward pending;
    pending.id = "大量裝備";
    pending.kind = ChessRewardKind::Equipment;
    for (const auto& equipment : content->equipment())
    {
        pending.options.push_back({
            std::format("equipment:{}", equipment.itemId),
            ChessRewardKind::Equipment,
            equipment.itemId,
        });
    }
    checkpoint.state.pendingRewards = {std::move(pending)};
    checkpoint.state.phase = ChessSessionPhase::RewardChoice;
    REQUIRE(checkpoint.restore(*session) == ChessCheckpointError::None);

    const auto compact = parseResponse(protocol.handleLine(
        R"({"id":2,"method":"observe","params":{"detail":"compact"}})"));
    REQUIRE(compact.ok);
    REQUIRE(compact.result);
    const auto pendingStart = compact.result->str.find("\"pending_reward\":{");
    REQUIRE(pendingStart != std::string::npos);
    const auto pendingJson = compact.result->str.substr(pendingStart);
    CHECK(pendingJson.contains("\"option_count\":13"));
    CHECK(pendingJson.contains("\"option_groups\""));
    CHECK_FALSE(pendingJson.contains("\"options\""));

    const auto legal = parseResponse(protocol.handleLine(
        R"({"id":3,"method":"legal_actions","params":{"action_type":"choose_reward"}})"));
    REQUIRE(legal.ok);
    REQUIRE(legal.result);
    CHECK(substringCount(legal.result->str, "\"value\":\"equipment:") == 13);
    CHECK(legal.result->str.contains("\"group\":\"1階武器\""));
    CHECK(legal.result->str.contains("\"group\":\"2階防具\""));
}

TEST_CASE("JSON protocol publishes action schemas and explains malformed payloads", "[chess][protocol][actions]")
{
    ChessJsonProtocol protocol(managementContent());
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":1,"method":"new","params":{"difficulty":"normal","seed":"0x0000000000000007"}})")).ok);

    const auto legalTypes = parseResponse(protocol.handleLine(
        R"({"id":20,"method":"legal_actions","params":{}})"));
    REQUIRE(legalTypes.ok);
    REQUIRE(legalTypes.result);
    CHECK(legalTypes.result->str.contains("\"set_deployment\""));
    CHECK_FALSE(legalTypes.result->str.contains("\"action_schema\""));

    const auto legal = parseResponse(protocol.handleLine(
        R"({"id":2,"method":"legal_actions","params":{"action_type":"set_deployment"}})"));
    REQUIRE(legal.ok);
    REQUIRE(legal.result);
    CHECK(legal.result->str.contains("\"action_schema\""));
    CHECK(legal.result->str.contains("\"chess_instance_ids\":\"整數陣列\""));
    CHECK(legal.result->str.contains("\"example\""));

    const auto invalid = parseResponse(protocol.handleLine(
        R"({"id":3,"method":"act","params":{"action":{"type":"set_deployment","ids":[1]}}})"));
    CHECK_FALSE(invalid.ok);
    CHECK(invalid.error_code == "invalid_action");
    REQUIRE(invalid.error_message);
    CHECK(invalid.error_message->contains("chess_instance_ids"));
    CHECK(invalid.error_message->contains("範例"));
}

TEST_CASE("JSON protocol publishes authoritative action cardinalities",
          "[chess][protocol][actions][cardinality]")
{
    ChessJsonProtocol managementProtocol(managementContent());
    REQUIRE(parseResponse(managementProtocol.handleLine(
        R"({"id":1,"method":"new","params":{"difficulty":"normal","seed":"0x0000000000000017"}})")).ok);
    const auto management = legalActionCardinalities(managementProtocol, 2);
    const auto& refresh = requireLegalAction(management, "refresh_shop");
    CHECK(refresh.minimum_selection == 0);
    CHECK(refresh.maximum_selection == 0);
    const auto& buy = requireLegalAction(management, "buy_shop_slot");
    CHECK(buy.minimum_selection == 1);
    CHECK(buy.maximum_selection == 1);
    const auto& deployment = requireLegalAction(management, "set_deployment");
    CHECK(deployment.minimum_selection == 0);
    CHECK(deployment.maximum_selection == kChessFormationSlotCount);

    const auto content = configuredMapChoiceContent();
    ChessJsonProtocol protocol(content);
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":3,"method":"new","params":{"difficulty":"normal","seed":"0x0000000000000018"}})")).ok);
    auto* session = const_cast<ChessGameSession*>(protocol.session());
    REQUIRE(session);

    auto managementCheckpoint = ChessSessionCheckpoint::capture(*session, 1);
    managementCheckpoint.state.roster.emplace(1, ChessSessionPiece{1, 10, 1});
    managementCheckpoint.state.equipmentInventory.emplace(1, ChessEquipmentInstance{1, 500});
    REQUIRE(managementCheckpoint.restore(*session) == ChessCheckpointError::None);
    const auto equipment = legalActionCardinalities(protocol, 4);
    const auto& sell = requireLegalAction(equipment, "sell_chess");
    CHECK(sell.minimum_selection == 1);
    CHECK(sell.maximum_selection == 1);
    const auto& equip = requireLegalAction(equipment, "equip");
    CHECK(equip.minimum_selection == 1);
    CHECK(equip.maximum_selection == 1);

    auto preparedCheckpoint = ChessSessionCheckpoint::capture(*session, 2);
    preparedCheckpoint.state.level = 1;
    preparedCheckpoint.state.roster.at(1).deployed = true;
    preparedCheckpoint.state.roster.emplace(2, ChessSessionPiece{2, 10, 1, true});
    ChessManagementRules::maintainFormation(preparedCheckpoint.state);
    auto prepared = ChessBattlePlanner::prepareRosterPreview(preparedCheckpoint.state, *content);
    prepared.kind = PreparedChessBattleKind::Campaign;
    prepared.stableBattleId = "cardinality";
    prepared.mapCandidates = {6, 17};
    prepared.units.push_back({.unitId = 3, .roleId = 20, .team = 1, .tier = 2});
    preparedCheckpoint.state.phase = ChessSessionPhase::BattlePreparation;
    preparedCheckpoint.state.options.positionSwapEnabled = true;
    preparedCheckpoint.state.preparedBattle = std::move(prepared);
    REQUIRE(preparedCheckpoint.restore(*session) == ChessCheckpointError::None);
    const auto preparation = legalActionCardinalities(protocol, 5);
    const auto& map = requireLegalAction(preparation, "choose_map");
    CHECK(map.minimum_selection == 1);
    CHECK(map.maximum_selection == 1);
    const auto& swap = requireLegalAction(preparation, "swap_positions");
    CHECK(swap.minimum_selection == 2);
    CHECK(swap.maximum_selection == 2);

    auto rewardCheckpoint = ChessSessionCheckpoint::capture(*session, 3);
    ChessPendingReward pending;
    pending.id = "piece:cardinality";
    pending.kind = ChessRewardKind::Piece;
    pending.options.push_back({"piece:10", ChessRewardKind::Piece, 10});
    rewardCheckpoint.state.phase = ChessSessionPhase::RewardChoice;
    rewardCheckpoint.state.preparedBattle.reset();
    rewardCheckpoint.state.pendingRewards = {std::move(pending)};
    REQUIRE(rewardCheckpoint.restore(*session) == ChessCheckpointError::None);
    const auto rewards = legalActionCardinalities(protocol, 6);
    const auto& reward = requireLegalAction(rewards, "choose_reward");
    CHECK(reward.minimum_selection == 1);
    CHECK(reward.maximum_selection == 1);
}

TEST_CASE("JSON protocol summary actions return changes without embedding observation metadata",
          "[chess][protocol][actions][summary]")
{
    ChessJsonProtocol protocol(managementContent());
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":1,"method":"new","params":{"difficulty":"normal","seed":"0x0000000000000015"}})")).ok);

    const auto summary = parseResponse(protocol.handleLine(
        R"({"id":2,"method":"act","params":{"action":{"type":"refresh_shop"}}})"));

    REQUIRE(summary.ok);
    REQUIRE(summary.result);
    CHECK(summary.result->str.size() < 2000);
    CHECK(summary.result->str.contains("\"accepted\":true"));
    CHECK(summary.result->str.contains("\"events\":[\"shop_refreshed\"]"));
    CHECK(summary.result->str.contains("\"money\":-2"));
    CHECK(summary.result->str.contains("\"shop_changed\":true"));
    CHECK(summary.result->str.contains("\"phase\":\"Management\""));
    CHECK(summary.result->str.contains("\"state_hash\""));
    CHECK_FALSE(summary.result->str.contains("\"next_observation\""));
    CHECK_FALSE(summary.result->str.contains("\"relevant_roles\""));
    CHECK_FALSE(summary.result->str.contains("\"current_stats\""));
    CHECK_FALSE(summary.result->str.contains("\"contributions\""));
    CHECK_FALSE(summary.result->str.contains("\"replay_sequence\""));
}

TEST_CASE("JSON action deltas reconstruct purchases and recursive merges", "[chess][protocol][delta]")
{
    using namespace ProtocolDetail;
    ChessJsonProtocol protocol(managementContent());
    REQUIRE(parseResponse(protocol.handleLine(R"({"method":"new"})")).ok);
    std::map<int, PieceDto> cachedRoster;
    for (int slot = 0; slot < 3; ++slot)
    {
        const auto response = parseResponse(protocol.handleLine(std::format(
            R"({{"method":"act","params":{{"action":{{"type":"buy_shop_slot","slot":{}}}}}}})", slot)));
        REQUIRE(response.ok);
        const auto delta = readJson<SummaryActionResultDto>(response.result->str);
        REQUIRE(delta);
        REQUIRE(delta->accepted);
        REQUIRE(delta->changes.shop);
        REQUIRE(delta->changes.roster_upserts);
        REQUIRE(delta->changes.removed_instance_ids);
        for (int id : *delta->changes.removed_instance_ids) cachedRoster.erase(id);
        for (const auto& piece : *delta->changes.roster_upserts) cachedRoster[piece.instance_id] = piece;
        CHECK(delta->money == protocol.session()->state().money);
        CHECK(cachedRoster.size() == protocol.session()->state().roster.size());
        for (const auto& [id, piece] : protocol.session()->state().roster)
        {
            REQUIRE(cachedRoster.contains(id));
            CHECK(cachedRoster.at(id).star == piece.star);
        }
        CHECK(delta->changes.shop->at(slot).role_id == -1);
        REQUIRE(delta->changes.upgrade_progress);
        CHECK(delta->changes.upgrade_progress->front().owned_copies == slot + 1);
    }
    CHECK(cachedRoster.begin()->second.star == 2);
    const auto observed = parseResponse(protocol.handleLine(R"({"method":"observe"})"));
    REQUIRE(observed.ok);
    CHECK(observed.result->str.contains("\"interest_gold\""));
    CHECK(observed.result->str.contains("\"free_shop_refresh_available\""));
    CHECK(observed.result->str.contains("\"remaining_ban_capacity\""));
    CHECK(observed.result->str.contains("\"content_fingerprint\""));
    CHECK_FALSE(observed.result->str.contains("\"talent_description\""));
    CHECK_FALSE(observed.result->str.contains("\"luck_stacks\""));
}

TEST_CASE("JSON action batches match individual actions and authoritative replay", "[chess][protocol][batch]")
{
    using namespace ProtocolDetail;
    ChessJsonProtocol single(managementContent());
    ChessJsonProtocol batch(managementContent());
    const std::string start = R"({"method":"new","params":{"seed":"0x0000000000000042"}})";
    REQUIRE(parseResponse(single.handleLine(start)).ok);
    REQUIRE(parseResponse(batch.handleLine(start)).ok);
    const std::vector<std::string> actions{
        R"({"type":"buy_shop_slot","slot":0})", R"({"type":"buy_shop_slot","slot":1})",
        R"({"type":"buy_shop_slot","slot":2})", R"({"type":"buy_exp"})", R"({"type":"buy_exp"})"};
    ActionsParams params{};
    params.detail = "compact";
    for (const auto& action : actions)
    {
        params.actions.push_back(glz::raw_json(action));
        const auto accepted = parseResponse(single.handleLine(
            "{\"method\":\"act\",\"params\":{\"action\":" + action + "}}"));
        REQUIRE(accepted.ok);
    }
    RequestDto request{};
    request.method = "act_batch";
    request.params = glz::raw_json(writeJson(params));
    const auto response = parseResponse(batch.handleLine(writeJson(request)));
    REQUIRE(response.ok);
    const auto result = readJson<BatchActionResultDto>(response.result->str);
    REQUIRE(result);
    CHECK(result->accepted_count == 5);
    CHECK_FALSE(result->failed_index);
    REQUIRE(result->next_observation);
    CHECK(batch.session()->observe().stateHash == single.session()->observe().stateHash);
    CHECK(serializeChessReplayJsonl(*batch.session()->exportReplay())
        == serializeChessReplayJsonl(*single.session()->exportReplay()));
    CHECK(batch.session()->journal().decisions().size() == 5);
}

TEST_CASE("JSON batches stop at rejection and validate syntax before applying actions", "[chess][protocol][batch]")
{
    using namespace ProtocolDetail;
    ChessJsonProtocol protocol(managementContent());
    REQUIRE(parseResponse(protocol.handleLine(R"({"method":"new"})")).ok);
    const auto response = parseResponse(protocol.handleLine(R"({"method":"act_batch","params":{"actions":[
        {"type":"buy_shop_slot","slot":0},{"type":"buy_shop_slot","slot":0},{"type":"refresh_shop"}]}})"));
    REQUIRE(response.ok);
    const auto batch = readJson<BatchActionResultDto>(response.result->str);
    REQUIRE(batch);
    CHECK(batch->accepted_count == 1);
    CHECK(batch->failed_index == 1);
    CHECK(batch->actions.size() == 2);
    CHECK_FALSE(batch->changes.accepted);
    CHECK(batch->actions.back().error_code == "empty_shop_slot");
    CHECK(protocol.session()->journal().decisions().size() == 1);
    const auto hash = protocol.session()->observe().stateHash;
    const auto malformed = parseResponse(protocol.handleLine(R"({"method":"act_batch","params":{"actions":[
        {"type":"refresh_shop"},{"type":"does_not_exist"}]}})"));
    CHECK_FALSE(malformed.ok);
    CHECK(protocol.session()->observe().stateHash == hash);
    CHECK_FALSE(parseResponse(protocol.handleLine(R"({"method":"act_batch","params":{"actions":[]}})")).ok);
}

TEST_CASE("JSON previews compute equipment and combo changes without altering live state", "[chess][protocol][preview]")
{
    using namespace ProtocolDetail;
    EffectRule equipmentRule{};
    equipmentRule.event = EffectEvent::BattleInitialized;
    ModifyAttributeAction attackBonus{};
    attackBonus.attribute = BattleAttribute::Attack;
    attackBonus.amount.flat = 25;
    attackBonus.operation = AttributeOperation::FlatAdd;
    equipmentRule.actions.push_back({EffectActionValue{attackBonus}});
    ChessJsonProtocol protocol(configuredMapChoiceContent({equipmentRule}));
    REQUIRE(parseResponse(protocol.handleLine(R"({"method":"new"})")).ok);
    REQUIRE(parseResponse(protocol.handleLine(R"({"method":"act","params":{"action":{"type":"buy_shop_slot","slot":0}}})")).ok);
    auto* session = const_cast<ChessGameSession*>(protocol.session());
    auto checkpoint = ChessSessionCheckpoint::capture(*session, 0);
    std::vector<ChessSemanticEvent> events;
    const int proxy = ChessManagementRules::grantPiece(checkpoint.state, session->content(), 30, events);
    const int equipment = ChessManagementRules::grantEquipment(checkpoint.state, 500, events);
    checkpoint.state.level = 1;
    REQUIRE(checkpoint.restore(*session) == ChessCheckpointError::None);
    REQUIRE(parseResponse(protocol.handleLine(std::format(
        R"({{"method":"act","params":{{"action":{{"type":"set_deployment","chess_instance_ids":[1,{}]}}}}}})", proxy))).ok);
    const auto hash = session->observe().stateHash;
    const auto random = session->random().state();
    const auto replay = serializeChessReplayJsonl(*session->exportReplay());
    const auto saves = protocol.handleLine(R"({"method":"list_saves"})");
    const auto response = parseResponse(protocol.handleLine(std::format(
        R"({{"method":"preview_actions","params":{{"actions":[{{"type":"equip","equipment_instance_id":{},"target_chess_instance_id":{}}}]}}}})", equipment, proxy)));
    CAPTURE(response.error_code, response.error_message);
    REQUIRE(response.ok);
    const auto preview = readJson<BatchActionResultDto>(response.result->str);
    REQUIRE(preview);
    CHECK(preview->accepted_count == 1);
    CHECK(preview->preview);
    REQUIRE(preview->changes.changes.equipment_inventory);
    REQUIRE(preview->changes.changes.combos);
    REQUIRE(preview->projected_units);
    const auto projected = std::ranges::find(*preview->projected_units, proxy,
        [](const auto& unit) { return unit.chess_instance_id.value(); });
    REQUIRE(projected != preview->projected_units->end());
    CHECK(projected->weapon == "配置選圖劍");
    REQUIRE(projected->stat_delta);
    CHECK(projected->stat_delta->attack == 25);
    CHECK(session->observe().stateHash == hash);
    CHECK(session->random().state() == random);
    CHECK(serializeChessReplayJsonl(*session->exportReplay()) == replay);
    CHECK(protocol.handleLine(R"({"method":"list_saves"})") == saves);
    const auto forbidden = parseResponse(protocol.handleLine(R"({"method":"preview_actions","params":{"actions":[{"type":"refresh_shop"}]}})"));
    CHECK(forbidden.error_code == "unsupported_preview_action");
    CHECK(session->observe().stateHash == hash);
}

TEST_CASE("JSON planning accounts for copy progress and remaining campaign experience", "[chess][protocol][plan]")
{
    using namespace ProtocolDetail;
    ChessJsonProtocol protocol(managementContent());
    REQUIRE(parseResponse(protocol.handleLine(R"({"method":"new"})")).ok);
    REQUIRE(parseResponse(protocol.handleLine(R"({"method":"act_batch","params":{"actions":[
        {"type":"buy_shop_slot","slot":0},{"type":"buy_shop_slot","slot":1},
        {"type":"buy_shop_slot","slot":2},{"type":"buy_shop_slot","slot":3}]}})")).ok);
    auto* session = const_cast<ChessGameSession*>(protocol.session());
    auto checkpoint = ChessSessionCheckpoint::capture(*session, 0);
    checkpoint.state.level = 1;
    checkpoint.state.experience = 2;
    checkpoint.state.fight = 26;
    REQUIRE(checkpoint.restore(*session) == ChessCheckpointError::None);
    const auto hash = session->observe().stateHash;
    const auto response = parseResponse(protocol.handleLine(R"({"method":"inspect_plan","params":{"role_ids":[10]}})"));
    REQUIRE(response.ok);
    const auto plan = readJson<PlanDto>(response.result->str);
    REQUIRE(plan);
    REQUIRE(plan->roles.size() == 1);
    CHECK(plan->roles.front().owned_copies == 4);
    CHECK(plan->roles.front().highest_star == 2);
    CHECK(plan->roles.front().copies_to_next_star == 5);
    CHECK(plan->experience_to_max_level == 14);
    CHECK(plan->remaining_campaign_experience == 12);
    CHECK(plan->paid_experience_needed == 2);
    CHECK(session->observe().stateHash == hash);
    CHECK_FALSE(parseResponse(protocol.handleLine(R"({"method":"inspect_plan","params":{"role_ids":[-1]}})")).ok);
}

TEST_CASE("JSON static catalog batches remain cacheable across state changes", "[chess][protocol][catalog]")
{
    ChessJsonProtocol protocol(configuredMapChoiceContent());
    REQUIRE(parseResponse(protocol.handleLine(R"({"method":"new"})")).ok);
    const std::string request = R"({"method":"inspect_catalog","params":{"role_ids":[10,20],"item_ids":[500],"combo_names":["配置選圖羈絆"]}})";
    const auto before = parseResponse(protocol.handleLine(request));
    REQUIRE(before.ok);
    REQUIRE(parseResponse(protocol.handleLine(R"({"method":"act","params":{"action":{"type":"buy_shop_slot","slot":0}}})")).ok);
    const auto after = parseResponse(protocol.handleLine(request));
    REQUIRE(after.ok);
    CHECK(before.result->str == after.result->str);
    CHECK(before.result->str.contains("\"talent_description\""));
    CHECK_FALSE(parseResponse(protocol.handleLine(R"({"method":"inspect_catalog","params":{"item_ids":[-999]}})")).ok);
}

TEST_CASE("JSON protocol battle preparation and start summaries stay bounded",
          "[chess][protocol][actions][summary][battle]")
{
    ChessJsonProtocol protocol(configuredMapChoiceContent());
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":1,"method":"new","params":{"difficulty":"normal","seed":"0x0000000000000018"}})")).ok);
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":2,"method":"act","params":{"action":{"type":"buy_shop_slot","slot":0}}})")).ok);
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":3,"method":"act","params":{"action":{"type":"buy_shop_slot","slot":1}}})")).ok);
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":4,"method":"act","params":{"action":{"type":"buy_shop_slot","slot":2}}})")).ok);
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":5,"method":"act","params":{"action":{"type":"set_deployment","chess_instance_ids":[4]}}})")).ok);

    const auto prepared = parseResponse(protocol.handleLine(
        R"({"id":6,"method":"act","params":{"action":{"type":"prepare_battle"}}})"));
    REQUIRE(prepared.ok);
    REQUIRE(prepared.result);
    CHECK(prepared.result->str.size() < 3000);
    CHECK(prepared.result->str.contains("\"events\":[\"battle_prepared\"]"));
    CHECK_FALSE(prepared.result->str.contains("\"next_observation\""));
    CHECK(prepared.result->str.contains("\"prepared_battle\""));

    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":7,"method":"act","params":{"action":{"type":"choose_map","map_id":6}}})")).ok);
    const auto started = parseResponse(protocol.handleLine(
        R"({"id":8,"method":"act","params":{"action":{"type":"start_battle"}}})"));
    REQUIRE(started.ok);
    REQUIRE(started.result);
    CHECK(started.result->str.size() < 4000);
    CHECK(started.result->str.contains("\"battle\":{"));
    CHECK(started.result->str.contains("\"outcome\""));
    CHECK_FALSE(started.result->str.contains("\"next_observation\""));
    CHECK_FALSE(started.result->str.contains("\"unit_stats\""));
    CHECK_FALSE(started.result->str.contains("\"effect_activations\""));
    CHECK_FALSE(started.result->str.contains("\"initial_board\""));

    const auto report = parseResponse(protocol.handleLine(
        R"({"id":9,"method":"inspect_last_battle","params":{}})"));
    REQUIRE(report.ok);
    REQUIRE(report.result);
    CHECK(report.result->str.contains("\"detail\":\"summary\""));
    CHECK(report.result->str.contains("\"unit_stats\""));
    CHECK_FALSE(report.result->str.contains("\"initial_board\""));
    CHECK_FALSE(report.result->str.contains("\"effect_activations\""));

    const auto compactReport = parseResponse(protocol.handleLine(
        R"({"id":10,"method":"inspect_last_battle","params":{"detail":"compact"}})"));
    REQUIRE(compactReport.ok);
    REQUIRE(compactReport.result);
    CHECK(compactReport.result->str.contains("\"initial_board\""));
    CHECK_FALSE(compactReport.result->str.contains("\"effect_activations\""));

    const auto events = parseResponse(protocol.handleLine(
        R"({"id":11,"method":"inspect_last_battle_events","params":{"limit":1}})"));
    REQUIRE(events.ok);
    REQUIRE(events.result);
    CHECK(events.result->str.contains("\"returned_count\":1"));
    CHECK(events.result->str.contains("\"next_cursor\":1"));
    CHECK_FALSE(events.result->str.contains("\"description\""));

    const auto filteredEvents = parseResponse(protocol.handleLine(
        R"({"id":12,"method":"inspect_last_battle_events","params":{"effect_types":["不存在的效果"]}})"));
    REQUIRE(filteredEvents.ok);
    REQUIRE(filteredEvents.result);
    CHECK(filteredEvents.result->str.contains("\"total_matching_count\":0"));

    const auto invalidRange = parseResponse(protocol.handleLine(
        R"({"id":13,"method":"inspect_last_battle_events","params":{"frame_range":{"start":10,"end":5}}})"));
    CHECK_FALSE(invalidRange.ok);
    CHECK(invalidRange.error_code == "invalid_params");
}

TEST_CASE("JSON protocol focused shop instance odds and ban inspections provide decision context",
          "[chess][protocol][inspect][management]")
{
    ChessJsonProtocol protocol(managementContent());
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":1,"method":"new","params":{"difficulty":"normal","seed":"0x0000000000000016"}})")).ok);
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":2,"method":"act","params":{"action":{"type":"buy_shop_slot","slot":0}}})")).ok);
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":3,"method":"act","params":{"action":{"type":"buy_shop_slot","slot":1}}})")).ok);

    const auto slot = parseResponse(protocol.handleLine(
        R"({"id":4,"method":"inspect_shop_slot","params":{"slot":2}})"));
    REQUIRE(slot.ok);
    REQUIRE(slot.result);
    CHECK(slot.result->str.contains("\"owned_copies\":2"));
    CHECK(slot.result->str.contains("\"purchase_result\":\"merge_to_2_star\""));
    CHECK(slot.result->str.contains("\"level_tier_probability\":1"));
    CHECK(slot.result->str.contains("\"gold_cost\":1"));

    const auto shop = parseResponse(protocol.handleLine(
        R"({"id":5,"method":"inspect_shop","params":{}})"));
    REQUIRE(shop.ok);
    REQUIRE(shop.result);
    CHECK(shop.result->str.contains("\"slots\""));
    CHECK(shop.result->str.contains("\"odds\""));
    CHECK(shop.result->str.contains("\"available_role_count\""));
    CHECK_FALSE(shop.result->str.contains("\"available_roles\""));

    const auto odds = parseResponse(protocol.handleLine(
        R"({"id":6,"method":"get_shop_odds","params":{}})"));
    REQUIRE(odds.ok);
    REQUIRE(odds.result);
    CHECK(odds.result->str.contains("\"tier\":1"));
    CHECK(odds.result->str.contains("\"probability\":1"));
    CHECK(odds.result->str.contains("\"available_role_count\":1"));
    CHECK(odds.result->str.contains("\"available_roles\""));

    const auto instance = parseResponse(protocol.handleLine(
        R"({"id":7,"method":"inspect_chess_instance","params":{"chess_instance_id":1}})"));
    REQUIRE(instance.ok);
    REQUIRE(instance.result);
    CHECK(instance.result->str.contains("\"current_stats\""));
    CHECK(instance.result->str.contains("\"same_star_copies\":2"));
    CHECK(instance.result->str.contains("\"copies_required_for_next_star\":1"));

    const auto bans = parseResponse(protocol.handleLine(
        R"({"id":8,"method":"inspect_bans","params":{}})"));
    REQUIRE(bans.ok);
    REQUIRE(bans.result);
    CHECK(bans.result->str.contains("\"current_ban_count\""));
    CHECK(bans.result->str.contains("\"remaining_ban_capacity\""));
    CHECK(bans.result->str.contains("禁棋只影響之後生成或刷新的商店"));
}

TEST_CASE("JSON protocol publishes economic previews and keeps verification hashes in full detail",
          "[chess][protocol][actions][economy]")
{
    ChessJsonProtocol protocol(managementContent());
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":1,"method":"new","params":{"difficulty":"normal","seed":"0x0000000000000013"}})")).ok);

    int legalRequestId = 2;
    const auto actionJson = [&](std::string_view type) {
        const auto legal = parseResponse(protocol.handleLine(std::format(
            R"({{"id":{},"method":"legal_actions","params":{{"action_type":"{}"}}}})",
            legalRequestId++,
            type)));
        REQUIRE(legal.ok);
        REQUIRE(legal.result);
        return legal.result->str;
    };
    const auto refresh = actionJson("refresh_shop");
    CHECK(refresh.contains("\"gold_cost\":2"));
    CHECK(refresh.contains("\"projected_gold_after\":98"));
    CHECK(refresh.contains("\"affected_option_count\":5"));
    const auto buyExp = actionJson("buy_exp");
    CHECK(buyExp.contains("\"gold_cost\":5"));
    CHECK(buyExp.contains("\"experience_gained\":5"));
    CHECK(buyExp.contains("\"projected_experience_after\":1"));
    CHECK(buyExp.contains("\"projected_level_after\":1"));
    const auto enemyReroll = actionJson("reroll_enemy_seed");
    CHECK(enemyReroll.contains("\"gold_cost\":3"));
    CHECK(enemyReroll.contains("\"projected_gold_after\":97"));

    const auto compact = parseResponse(protocol.handleLine(
        R"({"id":3,"method":"act","params":{"detail":"compact","action":{"type":"set_shop_locked","locked":true}}})"));
    REQUIRE(compact.ok);
    REQUIRE(compact.result);
    CHECK(compact.result->str.contains("\"state_hash\""));
    CHECK_FALSE(compact.result->str.contains("\"last_battle_digest\""));
    CHECK_FALSE(compact.result->str.contains("\"evidence_hash\""));

    const auto full = parseResponse(protocol.handleLine(
        R"({"id":4,"method":"act","params":{"detail":"full","action":{"type":"set_shop_locked","locked":false}}})"));
    REQUIRE(full.ok);
    REQUIRE(full.result);
    CHECK(full.result->str.contains("\"last_battle_digest\""));
    CHECK(full.result->str.contains("\"evidence_hash\""));
}

TEST_CASE("JSON protocol previews paid reward options and legendary equipment costs",
          "[chess][protocol][actions][economy][actual-config]")
{
    const auto content = syntheticContent();
    REQUIRE(content);
    REQUIRE(content->balance().legendaryShop.unlockFight > 0);
    ChessJsonProtocol protocol(content);
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":1,"method":"new","params":{"difficulty":"normal","seed":"0x0000000000000014"}})")).ok);
    auto* session = const_cast<ChessGameSession*>(protocol.session());
    REQUIRE(session);

    auto checkpoint = ChessSessionCheckpoint::capture(*session, 1);
    checkpoint.state.money = 100;
    checkpoint.state.fight = content->balance().legendaryShop.unlockFight;
    REQUIRE(checkpoint.restore(*session) == ChessCheckpointError::None);
    const auto legendaryLegal = parseResponse(protocol.handleLine(
        R"({"id":2,"method":"legal_actions","params":{"action_type":"buy_legendary_equipment"}})"));
    REQUIRE(legendaryLegal.ok);
    REQUIRE(legendaryLegal.result);
    const auto legendaryStart = legendaryLegal.result->str.find("\"type\":\"buy_legendary_equipment\"");
    REQUIRE(legendaryStart != std::string::npos);
    const auto legendary = legendaryLegal.result->str.substr(legendaryStart);
    CHECK(legendary.contains(std::format(
        "\"gold_cost\":{}",
        content->balance().legendaryShop.price)));
    CHECK(legendary.contains(std::format(
        "\"projected_gold_after\":{}",
        100 - content->balance().legendaryShop.price)));
    CHECK(legendary.contains(std::format(
        "價格 {} 金幣",
        content->balance().legendaryShop.price)));

    auto rewardCheckpoint = ChessSessionCheckpoint::capture(*session, 2);
    rewardCheckpoint.state.phase = ChessSessionPhase::RewardChoice;
    rewardCheckpoint.state.pendingRewards.clear();
    ChessPendingReward pending;
    pending.id = "經濟預覽獎勵";
    pending.kind = ChessRewardKind::Equipment;
    pending.additionalOptionCost = 7;
    for (const auto& equipment : content->equipment() | std::views::take(2))
    {
        pending.options.push_back({
            std::format("equipment:{}", equipment.itemId),
            ChessRewardKind::Equipment,
            equipment.itemId,
        });
    }
    REQUIRE(pending.options.size() == 2);
    pending.options.back().goldCost = 7;
    rewardCheckpoint.state.pendingRewards.push_back(std::move(pending));
    REQUIRE(rewardCheckpoint.restore(*session) == ChessCheckpointError::None);
    const auto rewardObserved = parseResponse(protocol.handleLine(
        R"({"id":3,"method":"observe","params":{}})"));
    REQUIRE(rewardObserved.ok);
    REQUIRE(rewardObserved.result);
    CHECK(rewardObserved.result->str.contains("\"additional_option_cost\":7"));
    const auto rewardLegal = parseResponse(protocol.handleLine(
        R"({"id":4,"method":"legal_actions","params":{"action_type":"choose_reward"}})"));
    REQUIRE(rewardLegal.ok);
    REQUIRE(rewardLegal.result);
    CHECK(rewardLegal.result->str.contains("\"gold_cost\":7"));
    CHECK(rewardLegal.result->str.contains("\"projected_gold_after\":93"));
    CHECK_FALSE(rewardLegal.result->str.contains("\"type\":\"reroll_reward\""));
}

TEST_CASE("JSON protocol act matches direct session execution", "[chess][protocol][determinism]")
{
    auto content = managementContent();
    ChessJsonProtocol protocol(content);
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":1,"method":"new","params":{"difficulty":"normal","seed":"0x0000000000000007"}})")).ok);
    ChessGameSession direct(content, 7);

    const auto response = parseResponse(protocol.handleLine(
        R"({"id":2,"method":"act","params":{"detail":"compact","action":{"type":"set_shop_locked","locked":true}}})"));
    ChessAction action;
    action.type = ChessActionType::SetShopLocked;
    action.value = true;
    const auto expected = direct.submitAndDrain(action);

    REQUIRE(response.ok);
    REQUIRE(response.result);
    ActionResultView actionResult;
    constexpr auto options = glz::opts{.error_on_unknown_keys = false};
    REQUIRE_FALSE(glz::read<options>(actionResult, response.result->str));
    CHECK(actionResult.accepted);
    REQUIRE(actionResult.events.size() == 1);
    CHECK(actionResult.events.front().type == "shop_lock_changed");
    CHECK(actionResult.events.front().value == 1);
    CHECK(actionResult.next_observation.phase == "Management");
    REQUIRE(protocol.session());
    CHECK(protocol.session()->state().shopLocked);
    CHECK(protocol.session()->observe().stateHash == direct.observe().stateHash);
    CHECK(protocol.session()->journal().evidenceHash() == expected.evidenceHash);
}

TEST_CASE("JSON protocol exports and verifies its active replay", "[chess][protocol][replay]")
{
    ChessJsonProtocol protocol(managementContent());
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":1,"method":"new","params":{"difficulty":"normal","seed":"0x0000000000000009"}})")).ok);
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":2,"method":"act","params":{"action":{"type":"buy_shop_slot","slot":0}}})")).ok);

    const auto exported = parseResponse(protocol.handleLine(R"({"id":3,"method":"export_replay","params":{}})"));
    REQUIRE(exported.ok);
    REQUIRE(exported.result);
    ExportView exportView;
    REQUIRE_FALSE(glz::read_json(exportView, exported.result->str));

    const auto request = glz::write_json(VerifyRequest{{"4"}, "verify_replay", {exportView.replay_jsonl}});
    REQUIRE(request);
    const auto verified = parseResponse(protocol.handleLine(request.value()));
    REQUIRE(verified.ok);
    REQUIRE(verified.result);
    VerifyView verifyView;
    constexpr auto options = glz::opts{.error_on_unknown_keys = false};
    REQUIRE_FALSE(glz::read<options>(verifyView, verified.result->str));
    CHECK(verifyView.valid);
}

TEST_CASE("JSON protocol verifies a replay without an active session", "[chess][protocol][replay]")
{
    const auto content = managementContent();
    ChessGameSession source(content, 10);
    ChessAction lock;
    lock.type = ChessActionType::SetShopLocked;
    lock.value = true;
    REQUIRE(source.submitAndDrain(lock).accepted);
    const auto replay = source.exportReplay();
    REQUIRE(replay);
    std::optional<Difficulty> requestedDifficulty;
    ChessJsonProtocol protocol([&](Difficulty difficulty) {
        requestedDifficulty = difficulty;
        return difficulty == Difficulty::Normal ? content : nullptr;
    });
    const auto request = glz::write_json(VerifyRequest{
        {"4"},
        "verify_replay",
        {serializeChessReplayJsonl(*replay)},
    });
    REQUIRE(request);

    const auto verified = parseResponse(protocol.handleLine(request.value()));

    REQUIRE(verified.ok);
    REQUIRE(verified.result);
    VerifyView view;
    constexpr auto options = glz::opts{.error_on_unknown_keys = false};
    REQUIRE_FALSE(glz::read<options>(view, verified.result->str));
    CHECK(view.valid);
    CHECK(requestedDifficulty == Difficulty::Normal);
    CHECK_FALSE(protocol.session());
}

TEST_CASE("JSON protocol reports malformed, missing-session, and unknown methods", "[chess][protocol]")
{
    ChessJsonProtocol protocol(managementContent());
    CHECK(parseResponse(protocol.handleLine("not json")).error_code == "malformed_request");
    CHECK(parseResponse(protocol.handleLine(R"({"id":1,"method":"observe","params":{}})")).error_code == "no_session");
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":2,"method":"new","params":{"difficulty":"normal","seed":"0x0000000000000001"}})")).ok);
    CHECK(parseResponse(protocol.handleLine(R"({"id":3,"method":"unknown","params":{}})")).error_code == "unknown_method");
}

TEST_CASE("JSON protocol exposes visible timeline replacement save operations", "[chess][protocol][save]")
{
    ChessJsonProtocol protocol(managementContent());
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":1,"method":"new","params":{"difficulty":"normal","seed":"0x0000000000000011"}})")).ok);
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":2,"method":"act","params":{"action":{"type":"set_shop_locked","locked":true}}})")).ok);
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":3,"method":"save_game","params":{"slot":"1","label":"鎖定"}})")).ok);
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":4,"method":"act","params":{"action":{"type":"set_shop_locked","locked":false}}})")).ok);

    const auto loaded = parseResponse(protocol.handleLine(
        R"({"id":5,"method":"load_game","params":{"slot":"1"}})"));
    REQUIRE(loaded.ok);
    REQUIRE(loaded.result);
    TimelineView timeline;
    constexpr auto options = glz::opts{.error_on_unknown_keys = false};
    REQUIRE_FALSE(glz::read<options>(timeline, loaded.result->str));
    CHECK(timeline.discarded_active_actions == 1);
    CHECK(timeline.restored_sequence == 1);
    REQUIRE(protocol.session());
    CHECK(protocol.session()->state().shopLocked);
}

TEST_CASE("JSON protocol exports and imports a portable save without activation", "[chess][protocol][save]")
{
    const auto content = managementContent();
    int contentLoads{};
    ChessJsonProtocol protocol([&](Difficulty difficulty) {
        ++contentLoads;
        return difficulty == Difficulty::Normal ? content : nullptr;
    });
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":1,"method":"new","params":{"difficulty":"normal","seed":"0x0000000000000012"}})")).ok);
    CHECK(contentLoads == 1);
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":2,"method":"save_game","params":{"slot":"source","label":"原始"}})")).ok);
    const auto exported = parseResponse(protocol.handleLine(
        R"({"id":3,"method":"export_save","params":{"slot":"source"}})"));
    REQUIRE(exported.ok);
    REQUIRE(exported.result);
    CHECK(exported.result->str.contains("\"checkpoint\":{"));
    CHECK_FALSE(exported.result->str.contains("\"payload\""));
    CHECK_FALSE(exported.result->str.contains("replay_jsonl"));
    SaveCheckpointView payload;
    REQUIRE_FALSE(glz::read_json(payload, exported.result->str));
    const auto request = glz::write_json(ImportSaveRequest{{"8"}, "import_save", {"copy", payload.checkpoint}});
    REQUIRE(request);
    CHECK(parseResponse(protocol.handleLine(request.value())).ok);
    CHECK(contentLoads == 1);
    CHECK(parseResponse(protocol.handleLine(
        R"({"id":9,"method":"inspect_save","params":{"slot":"copy"}})")).ok);
    REQUIRE(protocol.session());
    CHECK(protocol.session()->journal().decisions().empty());

    ChessCheckpointError checkpointError;
    auto incompatible = ChessSessionCheckpoint::fromData(payload.checkpoint, checkpointError);
    REQUIRE(incompatible);
    incompatible->replay.header.gameVersion = "另一個遊戲版本";
    const auto incompatibleRequest = glz::write_json(ImportSaveRequest{
        {"10"},
        "import_save",
        {"incompatible", incompatible->toData()},
    });
    REQUIRE(incompatibleRequest);
    const auto crossVersionResponse = parseResponse(protocol.handleLine(incompatibleRequest.value()));
    CHECK(crossVersionResponse.ok);
    CHECK(parseResponse(protocol.handleLine(
        R"({"id":11,"method":"inspect_save","params":{"slot":"incompatible"}})")).ok);
    CHECK(contentLoads == 1);
}

TEST_CASE("JSON protocol exports and imports portable save files natively", "[chess][protocol][save][file]")
{
    const auto path = std::filesystem::temp_directory_path() / "kys-chess-protocol-save-test.json";
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    ChessJsonProtocol protocol(managementContent());
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":1,"method":"new","params":{"difficulty":"normal","seed":"0x0000000000000013"}})")).ok);
    REQUIRE(parseResponse(protocol.handleLine(
        R"({"id":2,"method":"save_game","params":{"slot":"source","label":"原始"}})")).ok);
    const auto pathJson = glz::write_json(path.generic_string());
    REQUIRE(pathJson);

    const auto exported = parseResponse(protocol.handleLine(std::format(
        R"({{"id":3,"method":"export_save_file","params":{{"slot":"source","path":{}}}}})",
        pathJson.value())));
    REQUIRE(exported.ok);
    CHECK(std::filesystem::is_regular_file(path));

    const auto imported = parseResponse(protocol.handleLine(std::format(
        R"({{"id":4,"method":"import_save_file","params":{{"slot":"copy","path":{}}}}})",
        pathJson.value())));
    REQUIRE(imported.ok);
    CHECK(parseResponse(protocol.handleLine(
        R"({"id":5,"method":"inspect_save","params":{"slot":"copy"}})")).ok);
    std::filesystem::remove(path, ignored);
}
