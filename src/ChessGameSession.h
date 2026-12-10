#ifndef KYS_SRC_CHESS_GAME_SESSION_H
#define KYS_SRC_CHESS_GAME_SESSION_H

#include "ChessManagementRules.h"
#include "ChessReplayJournal.h"
#include "HeadlessBattleRunner.h"

#include <memory>
#include <optional>
#include <set>

namespace KysChess
{

struct ChessSessionCheckpoint;

enum class ChessSessionExecutionMode
{
    Full,
    ReplayVerification,
};

class ChessGameSession
{
public:
    ChessGameSession(
        std::shared_ptr<const ChessGameContent> content,
        std::uint64_t rootSeed,
        ChessSessionOptions options = { },
        ChessSessionExecutionMode executionMode = ChessSessionExecutionMode::Full);
    static std::unique_ptr<ChessGameSession> createStandaloneBattle(
        std::shared_ptr<const ChessGameContent> content,
        std::uint64_t rootSeed,
        PreparedChessBattle preparedBattle,
        ChessSessionOptions options = { });
    ~ChessGameSession();

    ChessGameplayObservation observe() const;
    static std::string errorDescription(ChessRuleErrorCode error);
    ChessRuleErrorCode validateAction(const ChessAction& action) const;
    std::vector<ChessLegalActionDescriptor> legalActions() const;
    ChessActionResult beginAction(const ChessAction& action);
    ChessAutomaticAdvanceResult advanceAutomatic(int frameBudget);
    ChessAutomaticAdvanceResult surrenderBattle();
    ChessActionResult submitAndDrain(const ChessAction& action);
    // Explicit cheat entry point: mutates live state without logging so explicit verification detects the mismatch.
    void grantUnjournaledCheatMoney(int amount);
    std::optional<ChessReplay> exportReplay() const;

    const ChessSessionState& state() const { return state_; }

    const ChessRunRandom& random() const { return random_; }

    const ChessReplayJournal& journal() const { return journal_; }

    const ChessGameContent& content() const { return *content_; }

    std::shared_ptr<const ChessGameContent> sharedContent() const { return content_; }

    const HeadlessBattleResult* lastBattleResult() const { return lastBattleResult_.get(); }

    const std::optional<PreparedChessBattle>& lastBattlePrepared() const { return lastBattlePrepared_; }

    bool transitionPending() const { return pendingTransition_ != nullptr; }

    bool isStableDecisionBoundary() const;
    bool isPostBattleAutosavePoint(ChessSessionPhase previousPhase) const;
    const Battle::BattleInitializationResult* pendingBattleInitialization() const;
    const Battle::BattleRuntimeSession* pendingBattleRuntime() const;
    const Battle::BattleRuntimeSession* presentationBattleRuntime() const;

private:
    ChessGameSession(
        std::shared_ptr<const ChessGameContent> content,
        std::uint64_t rootSeed,
        ChessSessionOptions options,
        ChessSessionExecutionMode executionMode,
        PreparedChessBattleKind kind);
    friend struct ChessSessionCheckpoint;
    friend class ChessApplicationSessionHost;
    static ChessReplayHeader makeReplayHeader(
        const ChessGameContent& content,
        std::uint64_t rootSeed,
        const ChessSessionOptions& options);
    void applyAction(const ChessAction& action, std::vector<ChessSemanticEvent>& events);
    ChessActionResult finalizeAction(
        ChessSessionPhase phase,
        const ChessAction& action,
        const ChessSha256& preStateHash,
        std::vector<ChessSemanticEvent> events);
    void discardPendingTransition();
    void replaceWith(ChessGameSession&& other);

    struct PendingTransition;

    std::shared_ptr<const ChessGameContent> content_;
    ChessSessionState state_;
    ChessRunRandom random_;
    ChessReplayJournal journal_;
    std::shared_ptr<HeadlessBattleResult> lastBattleResult_;
    std::shared_ptr<Battle::BattleRuntimeSession> lastBattleRuntime_;
    std::optional<PreparedChessBattle> lastBattlePrepared_;
    std::unique_ptr<PendingTransition> pendingTransition_;
    ChessSessionExecutionMode executionMode_{ };
    bool replayExportEnabled_ = true;
};

}    //namespace KysChess

#endif // KYS_SRC_CHESS_GAME_SESSION_H
