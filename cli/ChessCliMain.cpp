#ifndef __EMSCRIPTEN__
#include <boost/asio/post.hpp>
#include <boost/asio/thread_pool.hpp>
#endif

#include "BattleSetupFactory.h"
#include "ChessCliCommands.h"
#include "ChessCliController.h"
#include "ChessContentLoader.h"
#include "ChessPvp.h"
#include "ChessReplayArchive.h"
#include "ChessReplayJson.h"
#include "ChessReplayVerifier.h"
#include "ChessReplayTrace.h"
#include "ChessSaveFile.h"
#include "ChessStandaloneBattle.h"
#include "ChessTournament.h"
#include "ConsoleErrorReporting.h"
#include "HeadlessBattleRunner.h"
#include "Utf8Path.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cctype>
#include <charconv>
#include <filesystem>
#include <format>
#include <fstream>
#include <future>
#include <iostream>
#include <iterator>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <ranges>
#include <set>
#include <sstream>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <Windows.h>
#endif

namespace
{

struct Arguments
{
    std::string command = "play";
    std::filesystem::path replayPath;
    std::vector<std::filesystem::path> tournamentPaths;
    std::filesystem::path outputPath;
    std::filesystem::path jsonOutputPath;
    std::filesystem::path dataRoot;
    std::filesystem::path configRoot;
    std::filesystem::path autosaveFile;
    std::optional<std::filesystem::path> traceOutputPath;
    KysChess::Difficulty difficulty = KysChess::Difficulty::Normal;
    std::uint64_t seed = 1;
    std::optional<KysChess::ChessTalentId> talent;
    int battleSeedCount = KysChess::kDefaultChessTournamentBattleSeedCount;
    std::optional<int> workerCount;
    int seedSequenceIndex{};
    int leg{};
    std::size_t replaySequence{};
    KysChess::ChessCliOutputMode mode = KysChess::ChessCliOutputMode::Human;
    bool jsonl{};
    bool mcp{};
    bool commandExplicit{};
    bool difficultySpecified{};
    bool seedSpecified{};
    bool battleSeedCountSpecified{};
    bool seedSequenceIndexSpecified{};
    bool legSpecified{};
    bool replaySequenceSpecified{};
    bool outputPathSpecified{};
    bool jsonOutputPathSpecified{};
    bool autosaveFileSpecified{};
    bool compactSpecified{};
    bool jsonSpecified{};
};

struct ArgumentParseResult
{
    Arguments arguments;
    bool help{};
    std::string error;
};

struct CommandDefinition
{
    std::string_view name;
    std::size_t positionalCount{};
};

inline constexpr std::array<CommandDefinition, 9> kCommandDefinitions{{
    {"play", 0},
    {"new", 0},
    {"validate-content", 0},
    {"verify", 1},
    {"replay-prefix", 1},
    {"verify-pvp", 1},
    {"tournament", 1},
    {"tournament-battle", 2},
    {"pvp-battle", 2},
}};

std::optional<int> parseNonnegativeInt(std::string_view text)
{
    int value{};
    const auto result = std::from_chars(
        text.data(),
        text.data() + text.size(),
        value);
    return result.ec == std::errc{}
        && result.ptr == text.data() + text.size()
        && value >= 0
        ? std::optional(value)
        : std::nullopt;
}

const CommandDefinition* commandDefinition(std::string_view name)
{
    const auto found = std::ranges::find(kCommandDefinitions, name, &CommandDefinition::name);
    return found == kCommandDefinitions.end() ? nullptr : &*found;
}

void printUsage(std::ostream& output)
{
    output << "用法：\n"
              "  kys_chess_cli [play] [--difficulty easy|normal|hard] [--seed N] [--talent ID] [--compact]\n"
              "  kys_chess_cli new [--difficulty easy|normal|hard] [--seed N] [--talent ID] [--compact|--json]\n"
              "  kys_chess_cli --jsonl [--data-root 路徑] [--config-root 路徑] [--autosave-file 路徑]\n"
              "  kys_chess_cli --mcp [--data-root 路徑] [--config-root 路徑] [--autosave-file 路徑]\n"
              "  kys_chess_cli validate-content [--difficulty easy|normal|hard] [--data-root 路徑] [--config-root 路徑]\n"
              "  kys_chess_cli verify <重播檔>\n"
              "  kys_chess_cli replay-prefix <存檔> --sequence N --output <新存檔>\n"
              "  kys_chess_cli verify-pvp <離線對戰存檔> [--trace-output 決策快照.jsonl]\n"
              "  kys_chess_cli pvp-battle <我方存檔> <對方存檔> --seed <戰鬥種子> [--json]\n"
              "  kys_chess_cli tournament <存檔目錄> --seed N [--battle-seeds N] [--jobs N] [--output 報告.md] [--json-output 結果.json] [--json]\n"
              "  kys_chess_cli tournament-battle <存檔甲> <存檔乙> --seed N --seed-index N --leg 0|1 [--json]\n"
              "\n共用選項：\n"
              "  --data-root <路徑>       遊戲資料根目錄\n"
              "  --config-root <路徑>     棋局配置根目錄\n"
              "  --autosave-file <路徑>  JSONL/MCP 自動存檔，指定時預設啟用自動存檔\n"
              "  -h, --help               顯示本說明\n"
              "\n";
    output << KysChess::ChessCliController::helpText();
}

ArgumentParseResult parseArguments(int argc, char** argv)
{
    ArgumentParseResult result;
    const auto defaults = KysChess::discoverChessContentRoots(KysChess::currentExecutablePath());
    result.arguments.dataRoot = defaults.dataRoot;
    result.arguments.configRoot = defaults.configRoot;

    std::vector<std::filesystem::path> positionals;
    std::set<std::string> seenOptions;
    int index = 1;
    const auto optionValue = [&](std::string_view option) -> std::optional<std::string_view>
    {
        if (index >= argc)
        {
            result.error = std::format("選項 {} 缺少值", option);
            return std::nullopt;
        }
        return argv[index++];
    };
    while (index < argc)
    {
        const std::string_view value = argv[index++];
        if (!value.starts_with('-'))
        {
            if (!result.arguments.commandExplicit)
            {
                if (!commandDefinition(value))
                {
                    result.error = std::format("未知指令：{}", value);
                    return result;
                }
                result.arguments.command = value;
                result.arguments.commandExplicit = true;
            }
            else
            {
                positionals.emplace_back(value);
            }
            continue;
        }
        const std::string canonicalOption = value == "-h" ? "--help" : std::string(value);
        if (!seenOptions.insert(canonicalOption).second)
        {
            result.error = std::format("選項重複：{}", canonicalOption);
            return result;
        }
        if (value == "--help" || value == "-h")
        {
            result.help = true;
            continue;
        }
        if (value == "--jsonl")
        {
            result.arguments.jsonl = true;
        }
        else if (value == "--mcp")
        {
            result.arguments.mcp = true;
        }
        else if (value == "--compact")
        {
            if (result.arguments.jsonSpecified)
            {
                result.error = "--compact 與 --json 不可同時使用";
                return result;
            }
            result.arguments.compactSpecified = true;
            result.arguments.mode = KysChess::ChessCliOutputMode::Compact;
        }
        else if (value == "--json")
        {
            if (result.arguments.compactSpecified)
            {
                result.error = "--compact 與 --json 不可同時使用";
                return result;
            }
            result.arguments.jsonSpecified = true;
            result.arguments.mode = KysChess::ChessCliOutputMode::Json;
        }
        else if (value == "--data-root")
        {
            const auto path = optionValue(value);
            if (!path)
            {
                return result;
            }
            result.arguments.dataRoot = *path;
        }
        else if (value == "--config-root")
        {
            const auto path = optionValue(value);
            if (!path)
            {
                return result;
            }
            result.arguments.configRoot = *path;
        }
        else if (value == "--autosave-file")
        {
            const auto path = optionValue(value);
            if (!path)
            {
                return result;
            }
            result.arguments.autosaveFile = *path;
            result.arguments.autosaveFileSpecified = true;
        }
        else if (value == "--trace-output")
        {
            const auto path = optionValue(value);
            if (!path) return result;
            result.arguments.traceOutputPath = *path;
        }
        else if (value == "--output")
        {
            const auto path = optionValue(value);
            if (!path)
            {
                return result;
            }
            result.arguments.outputPath = *path;
            result.arguments.outputPathSpecified = true;
        }
        else if (value == "--json-output")
        {
            const auto path = optionValue(value);
            if (!path)
            {
                return result;
            }
            result.arguments.jsonOutputPath = *path;
            result.arguments.jsonOutputPathSpecified = true;
        }
        else if (value == "--difficulty")
        {
            const auto difficultyText = optionValue(value);
            if (!difficultyText)
            {
                return result;
            }
            const auto difficulty = KysChess::parseChessCliDifficulty(*difficultyText);
            if (!difficulty)
            {
                result.error = "--difficulty 必須是 easy、normal 或 hard";
                return result;
            }
            result.arguments.difficulty = *difficulty;
            result.arguments.difficultySpecified = true;
        }
        else if (value == "--talent")
        {
            const auto talentText = optionValue(value);
            if (!talentText) return result;
            const auto talent = KysChess::parseChessTalent(*talentText);
            if (!talent)
            {
                result.error = "--talent 必須是 divine_arms、late_bloomer、gambler、backbone 或 alliance";
                return result;
            }
            result.arguments.talent = talent;
        }
        else if (value == "--seed")
        {
            const auto seedText = optionValue(value);
            if (!seedText)
            {
                return result;
            }
            const auto seed = KysChess::parseChessCliSeed(*seedText);
            if (!seed)
            {
                result.error = "--seed 必須是十進位整數或 0x 十六進位整數";
                return result;
            }
            result.arguments.seed = *seed;
            result.arguments.seedSpecified = true;
        }
        else if (value == "--battle-seeds")
        {
            const auto countText = optionValue(value);
            if (!countText)
            {
                return result;
            }
            const auto count = parseNonnegativeInt(*countText);
            if (!count || *count == 0)
            {
                result.error = "--battle-seeds 必須是大於零的整數";
                return result;
            }
            result.arguments.battleSeedCount = *count;
            result.arguments.battleSeedCountSpecified = true;
        }
        else if (value == "--jobs")
        {
            const auto countText = optionValue(value);
            if (!countText)
            {
                return result;
            }
            const auto count = parseNonnegativeInt(*countText);
            if (!count || *count == 0)
            {
                result.error = "--jobs 必須是大於零的整數";
                return result;
            }
            result.arguments.workerCount = *count;
        }
        else if (value == "--seed-index")
        {
            const auto seedIndexText = optionValue(value);
            if (!seedIndexText)
            {
                return result;
            }
            const auto seedIndex = parseNonnegativeInt(*seedIndexText);
            if (!seedIndex)
            {
                result.error = "--seed-index 必須是非負整數";
                return result;
            }
            result.arguments.seedSequenceIndex = *seedIndex;
            result.arguments.seedSequenceIndexSpecified = true;
        }
        else if (value == "--sequence")
        {
            const auto sequenceText = optionValue(value);
            if (!sequenceText)
            {
                return result;
            }
            const auto sequence = parseNonnegativeInt(*sequenceText);
            if (!sequence)
            {
                result.error = "--sequence 必須是非負整數";
                return result;
            }
            result.arguments.replaySequence = static_cast<std::size_t>(*sequence);
            result.arguments.replaySequenceSpecified = true;
        }
        else if (value == "--leg")
        {
            const auto legText = optionValue(value);
            if (!legText)
            {
                return result;
            }
            const auto leg = parseNonnegativeInt(*legText);
            if (!leg || (*leg != 0 && *leg != 1))
            {
                result.error = "--leg 必須是 0 或 1";
                return result;
            }
            result.arguments.leg = *leg;
            result.arguments.legSpecified = true;
        }
        else
        {
            result.error = std::format("未知選項：{}", value);
            return result;
        }
    }

    if (result.help)
    {
        return result;
    }

    const auto& command = result.arguments.command;
    if (result.arguments.workerCount && command != "tournament")
    {
        result.error = "--jobs 只適用於 tournament";
        return result;
    }
    const auto* definition = commandDefinition(command);
    assert(definition);
    if (positionals.size() != definition->positionalCount)
    {
        result.error = std::format(
            "指令 {} 需要 {} 個位置參數，實際收到 {} 個",
            command,
            definition->positionalCount,
            positionals.size());
        return result;
    }
    if (command == "verify"
        || command == "replay-prefix"
        || command == "verify-pvp")
    {
        result.arguments.replayPath = positionals.front();
    }
    else if (command == "tournament" || command == "tournament-battle" || command == "pvp-battle")
    {
        result.arguments.tournamentPaths = std::move(positionals);
    }

    if (result.arguments.jsonl || result.arguments.mcp)
    {
        if (result.arguments.jsonl && result.arguments.mcp)
        {
            result.error = "--jsonl 與 --mcp 不可同時使用";
        }
        else if (result.arguments.commandExplicit
            || result.arguments.compactSpecified
            || result.arguments.jsonSpecified
            || result.arguments.difficultySpecified
            || result.arguments.seedSpecified
            || result.arguments.battleSeedCountSpecified
            || result.arguments.seedSequenceIndexSpecified
            || result.arguments.legSpecified
            || result.arguments.replaySequenceSpecified
            || result.arguments.outputPathSpecified
            || result.arguments.traceOutputPath.has_value()
            || result.arguments.jsonOutputPathSpecified)
        {
            result.error = result.arguments.mcp
                ? "--mcp 只可搭配 --data-root、--config-root 與 --autosave-file"
                : "--jsonl 只可搭配 --data-root、--config-root 與 --autosave-file";
        }
        return result;
    }

    if (result.arguments.autosaveFileSpecified)
    {
        result.error = "--autosave-file 只支援 JSONL 或 MCP 模式";
        return result;
    }

    if (result.arguments.traceOutputPath && command != "verify-pvp")
    {
        result.error = "--trace-output 只適用於 verify-pvp";
    }
    else if (result.arguments.traceOutputPath
        && (std::filesystem::weakly_canonical(*result.arguments.traceOutputPath)
                == std::filesystem::weakly_canonical(result.arguments.replayPath)
            || (std::filesystem::exists(*result.arguments.traceOutputPath)
                && std::filesystem::exists(result.arguments.replayPath)
                && std::filesystem::equivalent(*result.arguments.traceOutputPath, result.arguments.replayPath))))
    {
        result.error = "決策快照輸出不可覆寫原始存檔";
    }
    else if (result.arguments.difficultySpecified
        && command != "play"
        && command != "new"
        && command != "validate-content")
    {
        result.error = std::format("指令 {} 不支援 --difficulty", command);
    }
    else if (result.arguments.seedSpecified
        && command != "play"
        && command != "new"
        && command != "tournament"
        && command != "tournament-battle"
        && command != "pvp-battle")
    {
        result.error = std::format("指令 {} 不支援 --seed", command);
    }
    else if (result.arguments.compactSpecified && command != "play" && command != "new")
    {
        result.error = std::format("指令 {} 不支援 --compact", command);
    }
    else if (result.arguments.jsonSpecified
        && command != "new"
        && command != "tournament"
        && command != "tournament-battle"
        && command != "pvp-battle")
    {
        result.error = command == "play"
            ? "互動模式不支援 --json；機器通訊請使用 --jsonl，單次建立請使用 new --json"
            : std::format("指令 {} 不支援 --json", command);
    }
    else if ((result.arguments.battleSeedCountSpecified
                 || result.arguments.jsonOutputPathSpecified)
        && command != "tournament")
    {
        result.error = std::format("指令 {} 不支援賽事輸出選項", command);
    }
    else if (result.arguments.outputPathSpecified
        && command != "tournament"
        && command != "replay-prefix")
    {
        result.error = std::format("指令 {} 不支援 --output", command);
    }
    else if ((result.arguments.seedSequenceIndexSpecified || result.arguments.legSpecified)
        && command != "tournament-battle")
    {
        result.error = std::format("指令 {} 不支援單場賽事選項", command);
    }
    else if (command == "tournament" && !result.arguments.seedSpecified)
    {
        result.error = "tournament 必須指定 --seed";
    }
    else if (command == "pvp-battle"
        && (!result.arguments.seedSpecified
            || result.arguments.seed > std::numeric_limits<std::uint32_t>::max()))
    {
        result.error = "pvp-battle 必須指定 32 位元無號整數的 --seed";
    }
    else if (command == "tournament-battle"
        && (!result.arguments.seedSpecified
            || !result.arguments.seedSequenceIndexSpecified
            || !result.arguments.legSpecified))
    {
        result.error = "tournament-battle 必須指定 --seed、--seed-index 與 --leg";
    }
    else if (result.arguments.replaySequenceSpecified
        && command != "replay-prefix")
    {
        result.error = std::format("指令 {} 不支援 --sequence", command);
    }
    else if (command == "replay-prefix"
        && (!result.arguments.replaySequenceSpecified
            || !result.arguments.outputPathSpecified))
    {
        result.error = "replay-prefix 必須指定 --sequence 與 --output";
    }
    return result;
}

std::optional<std::string> readText(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input)
    {
        return std::nullopt;
    }
    return std::string(std::istreambuf_iterator<char>(input), {});
}

bool writeText(const std::filesystem::path& path, std::string_view text)
{
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(text.data(), static_cast<std::streamsize>(text.size()));
    return output.good();
}

KysChess::Difficulty replayDifficulty(const KysChess::ChessReplay& replay)
{
    return replay.header.difficulty == "easy"
        ? KysChess::Difficulty::Easy
        : replay.header.difficulty == "hard"
            ? KysChess::Difficulty::Hard
            : KysChess::Difficulty::Normal;
}

std::vector<std::filesystem::path> tournamentSavePaths(
    const std::filesystem::path& directory)
{
    std::vector<std::filesystem::path> result;
    if (!std::filesystem::is_directory(directory))
    {
        return result;
    }
    for (const auto& entry : std::filesystem::directory_iterator(directory))
    {
        if (!entry.is_regular_file())
        {
            continue;
        }
        auto extension = entry.path().extension().string();
        std::ranges::transform(extension, extension.begin(), [](unsigned char value) {
            return static_cast<char>(std::tolower(value));
        });
        if (extension == ".json")
        {
            result.push_back(entry.path());
        }
    }
    std::ranges::sort(result, {}, [](const auto& path) {
        return path.generic_u8string();
    });
    return result;
}

std::optional<KysChess::ChessTournamentSubmission> loadTournamentSubmission(
    const std::shared_ptr<const KysChess::ChessGameContent>& content,
    const std::filesystem::path& path,
    std::string& error)
{
    const auto payload = readText(path);
    if (!payload)
    {
        error = std::format("無法讀取參賽存檔 {}", KysChess::pathToUtf8(path));
        return std::nullopt;
    }
    const auto verification = KysChess::ChessPvpSaveVerifier::verify(
        content,
        *payload);
    if (!verification.valid)
    {
        error = std::format(
            "參賽存檔 {} 驗證失敗（序號 {}）：{}",
            KysChess::pathToUtf8(path),
            verification.sequence,
            verification.message);
        return std::nullopt;
    }

    KysChess::ChessTournamentSubmission result;
    result.name = KysChess::pathToUtf8(path.stem());
    result.source = KysChess::pathToUtf8(path.filename());
    result.payloadHash = KysChess::chessSha256(*payload);
    result.composition = verification.composition;
    return result;
}

std::optional<KysChess::ChessTournamentBattleRecord> runPvpBattle(
    const std::shared_ptr<const KysChess::ChessGameContent>& content,
    const KysChess::ChessTournamentSubmission& first,
    const KysChess::ChessTournamentSubmission& second,
    std::uint32_t seed,
    std::string& error)
{
    using namespace KysChess;
    ChessStandaloneBattleRequest request;
    request.stableBattleId = "offline_pvp";
    request.rootSeed = seed;
    request.battleSeed = seed;
    request.mapId = ChessPvpMapLayout::BattleId;
    request.layout = PreparedChessBattleLayout::PvpArena;
    request.teams[0] = chessStandaloneBattleTeam(first.composition);
    request.teams[1] = chessStandaloneBattleTeam(second.composition);
    auto build = ChessStandaloneBattle::prepare(content, request, error);
    if (!build)
    {
        return std::nullopt;
    }
    auto input = BattleSetupFactory::build(
        build->preparedBattle, *build->content, kChessBattleFrameLimit);
    const auto result = HeadlessBattleRunner::run(std::move(input));
    ChessTournamentBattleRecord record;
    record.battleSeed = seed;
    record.teamOneEntrantIndex = 1;
    record.outcome = chessTournamentBattleOutcome(result.summary);
    record.engineOutcome = result.summary.outcome;
    record.endFrame = result.summary.endFrame;
    record.digest = result.digest;
    return record;
}

std::string tournamentBattleOutcomeText(
    const KysChess::ChessTournamentBattleRecord& battle,
    const std::vector<KysChess::ChessTournamentSubmission>& submissions)
{
    using KysChess::ChessTournamentBattleOutcome;
    switch (battle.outcome)
    {
    case ChessTournamentBattleOutcome::TeamZeroVictory:
        return submissions[battle.teamZeroEntrantIndex].name + " 勝";
    case ChessTournamentBattleOutcome::TeamOneVictory:
        return submissions[battle.teamOneEntrantIndex].name + " 勝";
    case ChessTournamentBattleOutcome::Draw:
        return "和局";
    }
    std::unreachable();
}

std::string_view tournamentEntrantBattleOutcome(
    const KysChess::ChessTournamentBattleRecord& battle,
    int entrantIndex)
{
    using KysChess::ChessTournamentBattleOutcome;
    assert(entrantIndex == battle.teamZeroEntrantIndex
        || entrantIndex == battle.teamOneEntrantIndex);
    if (battle.outcome == ChessTournamentBattleOutcome::Draw)
    {
        return "D";
    }
    const int winnerIndex = battle.outcome == ChessTournamentBattleOutcome::TeamZeroVictory
        ? battle.teamZeroEntrantIndex
        : battle.teamOneEntrantIndex;
    return entrantIndex == winnerIndex ? "W" : "L";
}

std::string markdownTableText(std::string_view source)
{
    std::string result;
    result.reserve(source.size());
    for (const char value : source)
    {
        if (value == '|')
        {
            result += "\\|";
        }
        else if (value == '\r' || value == '\n')
        {
            result += ' ';
        }
        else
        {
            result += value;
        }
    }
    return result;
}

std::string tournamentMatrixCell(
    const KysChess::ChessTournamentResult& result,
    int rowEntrantIndex,
    int columnEntrantIndex)
{
    using namespace KysChess;
    assert(rowEntrantIndex != columnEntrantIndex);
    const auto pairing = std::ranges::find_if(
        result.roundRobin.pairings,
        [=](const auto& candidate) {
            return candidate.firstEntrantIndex == std::min(rowEntrantIndex, columnEntrantIndex)
                && candidate.secondEntrantIndex == std::max(rowEntrantIndex, columnEntrantIndex);
        });
    assert(pairing != result.roundRobin.pairings.end());
    const int pairingIndex = static_cast<int>(std::distance(
        result.roundRobin.pairings.begin(),
        pairing));

    std::string seedResults;
    for (int seedIndex = 0; seedIndex < static_cast<int>(result.roundRobin.battleSeeds.size()); ++seedIndex)
    {
        const ChessTournamentBattleRecord* rowAsTeamZero = nullptr;
        const ChessTournamentBattleRecord* rowAsTeamOne = nullptr;
        for (const auto& battle : result.roundRobin.battles)
        {
            if (battle.pairingIndex != pairingIndex
                || battle.seedSequenceIndex != seedIndex)
            {
                continue;
            }
            if (battle.teamZeroEntrantIndex == rowEntrantIndex)
            {
                rowAsTeamZero = &battle;
            }
            if (battle.teamOneEntrantIndex == rowEntrantIndex)
            {
                rowAsTeamOne = &battle;
            }
        }
        assert(rowAsTeamZero);
        assert(rowAsTeamOne);
        if (!seedResults.empty())
        {
            seedResults += ", ";
        }
        seedResults += std::format(
            "{}/{}",
            tournamentEntrantBattleOutcome(*rowAsTeamZero, rowEntrantIndex),
            tournamentEntrantBattleOutcome(*rowAsTeamOne, rowEntrantIndex));
    }

    const int rowHalfPoints = pairing->firstEntrantIndex == rowEntrantIndex
        ? pairing->firstHalfPoints
        : pairing->secondHalfPoints;
    const int columnHalfPoints = pairing->firstEntrantIndex == columnEntrantIndex
        ? pairing->firstHalfPoints
        : pairing->secondHalfPoints;
    return std::format(
        "**{}–{}** · [{}]",
        chessTournamentHalfPointsText(rowHalfPoints),
        chessTournamentHalfPointsText(columnHalfPoints),
        seedResults);
}

void printTournamentMarkdownResult(
    const KysChess::ChessTournamentResult& result,
    std::ostream& output)
{
    using namespace KysChess;
    output << "# 賽事結果\n\n";
    output << std::format("- 賽事種子：`0x{:016x}`\n", result.options.seed);
    output << "- 賽制：完整循環賽；最高總分相同者並列冠軍，不另行加賽。\n";
    output << "- 參賽順序：依 UTF-8 檔名升冪排列並指派索引。\n";
    output << "- 隊伍分配：場次 0 由配對第一位擔任隊伍 0；場次 1 交換雙方。\n\n";

    output << "## 參賽陣容\n\n";
    output << "| 索引 | 陣容 | 檔名 |\n";
    output << "|---:|---|---|\n";
    for (int index = 0; index < static_cast<int>(result.submissions.size()); ++index)
    {
        const auto& submission = result.submissions[index];
        output << std::format(
            "| {} | {} | {} |\n",
            index,
            markdownTableText(submission.name),
            markdownTableText(submission.source));
    }

    output << "\n## 共用戰鬥種子\n\n";
    output << "| 種子序號 | 戰鬥種子 |\n";
    output << "|---:|---:|\n";
    for (int index = 0; index < static_cast<int>(result.roundRobin.battleSeeds.size()); ++index)
    {
        output << std::format("| S{} | {} |\n", index, result.roundRobin.battleSeeds[index]);
    }

    output << "\n## 陣容對戰矩陣\n\n";
    output << "每格皆從左側列陣容的角度顯示，格式為 `總分 · [S0, S1, S2]`。"
           << "例如 `3–3 · [L/W, L/W, W/L]` 中，每個結果的第一個字母是該陣容擔任隊伍 0 時的結果，"
           << "第二個字母是擔任隊伍 1 時的結果；`W`、`L`、`D` 分別代表勝、敗、和。\n\n";
    output << "| 陣容 \\ 對手 |";
    for (const auto& submission : result.submissions)
    {
        output << ' ' << markdownTableText(submission.name) << " |";
    }
    output << "\n|---|";
    for (std::size_t index = 0; index < result.submissions.size(); ++index)
    {
        output << "---|";
    }
    output << '\n';
    for (int row = 0; row < static_cast<int>(result.submissions.size()); ++row)
    {
        output << "| " << markdownTableText(result.submissions[row].name) << " |";
        for (int column = 0; column < static_cast<int>(result.submissions.size()); ++column)
        {
            output << ' ';
            if (row == column)
            {
                output << "—";
            }
            else
            {
                output << tournamentMatrixCell(result, row, column);
            }
            output << " |";
        }
        output << '\n';
    }

    output << "\n## 逐場戰鬥紀錄\n\n";
    int battleIndex = 0;
    for (const auto& battle : result.roundRobin.battles)
    {
        output << std::format(
            "- `#{:03}` 配對 {} · S{}=`{}` · 場次 {} · 隊伍 0：{} · 隊伍 1：{} · **{}**\n",
            battleIndex + 1,
            battle.pairingIndex,
            battle.seedSequenceIndex,
            battle.battleSeed,
            battle.leg,
            markdownTableText(result.submissions[battle.teamZeroEntrantIndex].name),
            markdownTableText(result.submissions[battle.teamOneEntrantIndex].name),
            tournamentBattleOutcomeText(battle, result.submissions));
        ++battleIndex;
    }

    output << "\n## 最終排名\n\n";
    output << "| 名次 | 索引 | 陣容 | 總分 | 勝 | 和 | 敗 |\n";
    output << "|---:|---:|---|---:|---:|---:|---:|\n";
    for (const auto& standing : result.standings)
    {
        output << std::format(
            "| {} | {} | {} | {} | {} | {} | {} |\n",
            standing.rank,
            standing.entrantIndex,
            markdownTableText(result.submissions[standing.entrantIndex].name),
            chessTournamentHalfPointsText(standing.halfPoints),
            standing.battleWins,
            standing.battleDraws,
            standing.battleLosses);
    }
    output << "\n## "
           << (result.championEntrantIndices.size() > 1 ? "並列冠軍" : "冠軍")
           << "\n\n";
    for (const int entrantIndex : result.championEntrantIndices)
    {
        output << "- " << result.submissions[entrantIndex].name << '\n';
    }
    output << "\n## 單場重現\n\n";
    output << "請依配對順序傳入 `<第一存檔> <第二存檔>`，再指定相同種子序號與場次。\n\n";
    output << "```powershell\n";
    output << "kys_chess_cli tournament-battle <第一存檔> <第二存檔> --seed <賽事種子> --seed-index <序號> --leg <0|1>\n";
    output << "```\n";
}

}

int main(int argc, char** argv)
{
    configureConsoleErrorReporting();
#ifdef _WIN32
    SetConsoleCP(CP_UTF8);
    SetConsoleOutputCP(CP_UTF8);
#endif
    using namespace KysChess;
    const auto parsed = parseArguments(argc, argv);
    if (parsed.help)
    {
        printUsage(std::cout);
        return 0;
    }
    if (!parsed.error.empty())
    {
        std::cerr << "錯誤：" << parsed.error << "\n\n";
        printUsage(std::cerr);
        return 2;
    }
    const auto& arguments = parsed.arguments;
    std::map<Difficulty, std::shared_ptr<const ChessGameContent>> cache;
    const auto provider = [&](Difficulty difficulty) -> std::shared_ptr<const ChessGameContent> {
        if (const auto found = cache.find(difficulty); found != cache.end())
        {
            return found->second;
        }
        ChessContentLoadOptions options;
        options.dataRoot = arguments.dataRoot;
        options.configRoot = arguments.configRoot;
        options.difficulty = difficulty;
        options.diagnostics = [](const ChessDiagnostic& diagnostic) {
            std::cerr << "[" << diagnostic.source << "] " << diagnostic.message << '\n';
        };
        auto loaded = ChessContentLoader::load(options);
        if (!loaded)
        {
            return {};
        }
        auto content = std::make_shared<const ChessGameContent>(std::move(*loaded));
        cache.emplace(difficulty, content);
        return content;
    };

    if (arguments.command == "validate-content")
    {
        const std::array allDifficulties{
            Difficulty::Easy,
            Difficulty::Normal,
            Difficulty::Hard,
        };
        const auto difficultyLabel = [](Difficulty difficulty) -> std::string_view
        {
            switch (difficulty)
            {
            case Difficulty::Easy: return "easy";
            case Difficulty::Normal: return "normal";
            case Difficulty::Hard: return "hard";
            }
            assert(false);
            return {};
        };
        bool valid = true;
        for (const auto difficulty : allDifficulties)
        {
            if (arguments.difficultySpecified && arguments.difficulty != difficulty)
            {
                continue;
            }
            if (provider(difficulty))
            {
                std::cout << "內容驗證成功：" << difficultyLabel(difficulty) << '\n';
            }
            else
            {
                std::cerr << "內容驗證失敗：" << difficultyLabel(difficulty) << '\n';
                valid = false;
            }
        }
        return valid ? 0 : 1;
    }

    if (arguments.command == "replay-prefix")
    {
        const auto source = readChessCheckpointFile(arguments.replayPath);
        if (!source)
        {
            std::cerr << "無法讀取存檔：" << source.error() << '\n';
            return 2;
        }
        const auto content = provider(replayDifficulty(source->replay));
        if (!content)
        {
            return 2;
        }
        auto reconstruction = ChessReplayVerifier::reconstructPrefix(
            content,
            source->replay,
            arguments.replaySequence);
        if (!reconstruction.verification.valid)
        {
            std::cerr << "序號 " << reconstruction.verification.sequence
                      << "：" << reconstruction.verification.message << '\n';
            return 1;
        }
        assert(reconstruction.reconstructedSession);
        const auto label = source->label.empty()
            ? std::format("重播前綴序號 {}", arguments.replaySequence)
            : std::format(
                  "{}（重播前綴序號 {}）",
                  source->label,
                  arguments.replaySequence);
        const auto checkpoint = ChessSessionCheckpoint::capture(
            *reconstruction.reconstructedSession,
            source->saveRevision + 1,
            label);
        const auto written = writeChessCheckpointFile(
            arguments.outputPath,
            checkpoint);
        if (!written)
        {
            std::cerr << "無法寫入存檔：" << written.error() << '\n';
            return 2;
        }
        std::cout << std::format(
            "已驗證並匯出重播前綴序號 {}：{}\n",
            arguments.replaySequence,
            pathToUtf8(std::filesystem::absolute(arguments.outputPath).lexically_normal()));
        return 0;
    }

    if (arguments.command == "verify")
    {
        ChessReplayArchiveError archiveError;
        auto jsonl = arguments.replayPath.extension() == ".kysreplay"
            ? ChessReplayArchive::readReplayJsonl(arguments.replayPath, archiveError)
            : readText(arguments.replayPath);
        if (!jsonl)
        {
            std::cerr << "無法讀取重播檔案\n";
            return 2;
        }
        ChessReplayJsonError parseError;
        const auto replay = parseChessReplayJsonl(*jsonl, parseError);
        if (!replay)
        {
            std::cerr << parseError.message << '\n';
            return 2;
        }
        const auto content = provider(replayDifficulty(*replay));
        if (!content)
        {
            return 2;
        }
        const auto verification = ChessReplayVerifier::verify(content, *replay);
        if (!verification.valid)
        {
            std::cerr << "序號 " << verification.sequence << "：" << verification.message << '\n';
            return 1;
        }
        std::cout << "重播驗證成功\n";
        return 0;
    }

    if (arguments.command == "verify-pvp")
    {
        const auto payload = readText(arguments.replayPath);
        if (!payload)
        {
            std::cerr << "無法讀取離線對戰存檔\n";
            return 2;
        }
        const auto content = provider(Difficulty::Hard);
        if (!content)
        {
            return 2;
        }
        std::ofstream traceOutput;
        std::optional<ChessReplayTraceWriter> traceWriter;
        ChessReplayObserver observer;
        if (arguments.traceOutputPath)
        {
            traceOutput.open(*arguments.traceOutputPath, std::ios::binary | std::ios::trunc);
            if (!traceOutput)
            {
                std::cerr << "無法寫入決策快照\n";
                return 2;
            }
            traceWriter.emplace(traceOutput, *content);
            observer = [&](std::size_t sequence, const ChessGameSession& session) {
                traceWriter->observe(sequence, session);
            };
        }
        ChessPvpSaveVerifier verifier(content, *payload, std::move(observer));
        while (!verifier.finished())
        {
            verifier.step(1, std::numeric_limits<int>::max());
        }
        const auto verification = verifier.takeResult();
        if (traceWriter)
        {
            traceWriter->finish(verification);
            traceOutput.flush();
            if (!traceOutput)
            {
                std::cerr << "寫入決策快照失敗\n";
                return 2;
            }
        }
        if (!verification.valid)
        {
            std::cerr << "序號 " << verification.sequence << "：" << verification.message << '\n';
            return 1;
        }
        std::cout << "離線對戰存檔驗證成功\n";
        return 0;
    }

    if (arguments.command == "tournament"
        || arguments.command == "tournament-battle"
        || arguments.command == "pvp-battle")
    {
        const auto content = provider(Difficulty::Hard);
        if (!content)
        {
            return 2;
        }
        if (arguments.command == "tournament-battle" || arguments.command == "pvp-battle")
        {
            assert(arguments.tournamentPaths.size() == 2);
            std::string error;
            auto first = loadTournamentSubmission(
                content,
                arguments.tournamentPaths[0],
                error);
            if (!first)
            {
                std::cerr << error << '\n';
                return 2;
            }
            auto second = loadTournamentSubmission(
                content,
                arguments.tournamentPaths[1],
                error);
            if (!second)
            {
                std::cerr << error << '\n';
                return 2;
            }
            const auto battle = arguments.command == "pvp-battle"
                ? runPvpBattle(content, *first, *second, static_cast<std::uint32_t>(arguments.seed), error)
                : ChessTournamentRunner::runBattle(
                    content,
                    *first,
                    *second,
                    arguments.seed,
                    arguments.seedSequenceIndex,
                    arguments.leg,
                    error);
            if (!battle)
            {
                std::cerr << error << '\n';
                return 1;
            }
            if (arguments.mode == ChessCliOutputMode::Json)
            {
                std::string_view outcome;
                switch (battle->outcome)
                {
                case ChessTournamentBattleOutcome::TeamZeroVictory:
                    outcome = battle->teamZeroEntrantIndex == 0 ? "first_victory" : "second_victory";
                    break;
                case ChessTournamentBattleOutcome::TeamOneVictory:
                    outcome = battle->teamOneEntrantIndex == 0 ? "first_victory" : "second_victory";
                    break;
                case ChessTournamentBattleOutcome::Draw:
                    outcome = "draw";
                    break;
                }
                std::cout << std::format(
                    "{{\"{}\":\"0x{:016x}\",\"seed_sequence_index\":{},\"battle_seed\":{},\"leg\":{},\"outcome\":\"{}\",\"end_frame\":{},\"digest_sha256\":\"{}\"}}\n",
                    arguments.command == "pvp-battle" ? "root_seed" : "tournament_seed",
                    arguments.seed,
                    battle->seedSequenceIndex,
                    battle->battleSeed,
                    battle->leg,
                    outcome,
                    battle->endFrame,
                    chessSha256Hex(battle->digest));
            }
            else
            {
                const std::vector submissions{*first, *second};
                std::cout << std::format(
                    "種子序號 [{}]，戰鬥種子 {}，場次 {}：{}（隊伍 0） vs {}（隊伍 1） -> {}，{} 幀，{}\n",
                    battle->seedSequenceIndex,
                    battle->battleSeed,
                    battle->leg,
                    submissions[battle->teamZeroEntrantIndex].name,
                    submissions[battle->teamOneEntrantIndex].name,
                    tournamentBattleOutcomeText(*battle, submissions),
                    battle->endFrame,
                    chessSha256Hex(battle->digest));
            }
            return 0;
        }

        if (arguments.tournamentPaths.size() != 1)
        {
            std::cerr << "用法：kys_chess_cli tournament <存檔目錄> --seed N [--battle-seeds N] [--jobs N] [--output 報告.md] [--json-output 結果.json] [--json]\n";
            return 2;
        }
        auto savePaths = tournamentSavePaths(arguments.tournamentPaths.front());
        const auto saveDirectory = std::filesystem::absolute(
            arguments.tournamentPaths.front()).lexically_normal();
        const std::array outputPaths{
            arguments.outputPath,
            arguments.jsonOutputPath,
        };
        if (!arguments.outputPath.empty()
            && !arguments.jsonOutputPath.empty()
            && std::filesystem::absolute(arguments.outputPath).lexically_normal()
                == std::filesystem::absolute(arguments.jsonOutputPath).lexically_normal())
        {
            std::cerr << "Markdown 報告與 JSON 結果必須使用不同的輸出路徑\n";
            return 2;
        }
        for (const auto& outputPath : outputPaths)
        {
            if (outputPath.empty())
            {
                continue;
            }
            const auto outputDirectory = std::filesystem::absolute(
                outputPath).lexically_normal().parent_path();
            if (saveDirectory == outputDirectory)
            {
                std::cerr << "賽事結果不可寫入參賽存檔目錄，避免下次執行誤當成參賽存檔\n";
                return 2;
            }
        }
        if (savePaths.size() < 2)
        {
            std::cerr << "參賽目錄至少需要兩個 .json 存檔\n";
            return 2;
        }
        ChessTournamentOptions options;
        options.seed = arguments.seed;
        options.battleSeedCount = arguments.battleSeedCount;
#ifdef __EMSCRIPTEN__
        options.workerCount = arguments.workerCount.value_or(1);
#else
        options.workerCount = arguments.workerCount.value_or(
            static_cast<int>(std::max(1u, std::thread::hardware_concurrency() / 2)));
#endif
        std::vector<ChessTournamentSubmission> submissions(savePaths.size());
        std::cerr << "正在驗證 " << savePaths.size() << " 份存檔，使用 "
                  << options.workerCount << " 個工作執行緒\n";
        {
            std::mutex progressMutex;
            std::size_t verified{};
#ifndef __EMSCRIPTEN__
            boost::asio::thread_pool pool(std::min(
                static_cast<std::size_t>(options.workerCount), savePaths.size()));
#endif
            std::vector<std::future<std::string>> verifications;
            verifications.reserve(savePaths.size());
            for (std::size_t index = 0; index < savePaths.size(); ++index)
            {
                auto verify = [&, index]
                {
                    std::string error;
                    auto submission = loadTournamentSubmission(content, savePaths[index], error);
                    if (!submission)
                    {
                        return error;
                    }
                    submissions[index] = std::move(*submission);
                    const std::lock_guard lock(progressMutex);
                    std::cerr << "已驗證 " << ++verified << '/' << savePaths.size()
                              << "：" << submissions[index].name << '\n';
                    return std::string{};
                };
#ifndef __EMSCRIPTEN__
                std::packaged_task<std::string()> task(std::move(verify));
                verifications.push_back(task.get_future());
                boost::asio::post(pool, std::move(task));
#else
                verifications.push_back(std::async(std::launch::deferred, std::move(verify)));
#endif
            }
            for (auto& future : verifications)
            {
                const auto error = future.get();
                if (!error.empty())
                {
                    std::cerr << error << '\n';
                    return 2;
                }
            }
#ifndef __EMSCRIPTEN__
            pool.join();
#endif
        }
        std::cerr << "開始賽事戰鬥，使用 " << options.workerCount << " 個工作執行緒\n";
        std::string error;
        const auto result = ChessTournamentRunner::run(
            content,
            std::move(submissions),
            options,
            error,
            [](std::size_t completed, const ChessTournamentBattleRecord&) {
                std::cerr << '\r' << "已完成 " << completed << " 場戰鬥" << std::flush;
            });
        std::cerr << '\n';
        if (!result)
        {
            std::cerr << error << '\n';
            return 1;
        }
        std::ostringstream reportOutput;
        printTournamentMarkdownResult(*result, reportOutput);
        const auto report = std::move(reportOutput).str();
        const auto json = serializeChessTournamentResultJson(*result);
        if (json.empty())
        {
            std::cerr << "無法序列化賽事結果\n";
            return 1;
        }
        if (!arguments.outputPath.empty()
            && !writeText(arguments.outputPath, report))
        {
            std::cerr << "無法寫出 Markdown 賽事報告 " << pathToUtf8(arguments.outputPath) << '\n';
            return 2;
        }
        if (!arguments.jsonOutputPath.empty()
            && !writeText(arguments.jsonOutputPath, json))
        {
            std::cerr << "無法寫出 JSON 賽事結果 " << pathToUtf8(arguments.jsonOutputPath) << '\n';
            return 2;
        }
        if (arguments.mode == ChessCliOutputMode::Json)
        {
            std::cout << json << '\n';
        }
        else
        {
            std::cout << report;
            if (!arguments.outputPath.empty())
            {
                std::cout << "Markdown 報告已寫入：" << pathToUtf8(arguments.outputPath) << '\n';
            }
            if (!arguments.jsonOutputPath.empty())
            {
                std::cout << "JSON 結果已寫入：" << pathToUtf8(arguments.jsonOutputPath) << '\n';
            }
        }
        return 0;
    }

    ChessJsonProtocolOptions protocolOptions;
    if (arguments.autosaveFileSpecified)
    {
        protocolOptions.autosaveFile = arguments.autosaveFile;
    }
    ChessCliController controller(provider, std::move(protocolOptions));
    if (arguments.mcp)
    {
        return controller.runMcp(std::cin, std::cout);
    }
    if (arguments.jsonl)
    {
        return controller.runJsonl(std::cin, std::cout);
    }
    auto initialOutput = controller.newSession(
        arguments.difficulty,
        arguments.seed,
        arguments.mode,
        arguments.talent);
    std::cout << initialOutput;
    if (!initialOutput.empty() && !initialOutput.ends_with('\n'))
    {
        std::cout << '\n';
    }
    if (arguments.command == "new")
    {
        return 0;
    }
    return controller.runInteractive(std::cin, std::cout, arguments.mode);
}
