#pragma once
#include "core/GameTypes.hpp"
#include "core/Types.hpp"
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ga {

class DatabaseManager {
public:
    DatabaseManager();
    ~DatabaseManager();

    DatabaseManager(const DatabaseManager&) = delete;
    DatabaseManager& operator=(const DatabaseManager&) = delete;

    bool connect(const DbConfig& config, std::string& outError);
    bool isConnected() const;

    // Static Catalogs
    std::vector<CardCatalogEntry> loadCardsCatalog(std::string& outError);
    std::vector<CharmCatalogEntry> loadCharmsCatalog(std::string& outError);
    std::vector<StampCatalogEntry> loadStampsCatalog(std::string& outError);
    std::vector<PatternCatalogEntry> loadPatternsCatalog(std::string& outError);

    // Authentication (Salted SHA-256 + Prepared Statements)
    bool registerPlayer(const std::string& username, const std::string& password,
                        int& outPlayerId, std::string& outError);
    bool loginPlayer(const std::string& username, const std::string& password,
                     int& outPlayerId, std::string& outError);

    // Run Lifecycle (sp_init_run + Save/Resume)
    bool createRun(int playerId, uint64_t seed, int& outRunId, std::string& outError);
    int findActiveRunId(int playerId, std::string& outError); // 0 if none
    bool loadRunState(int runId, RunStateData& outState, std::string& outError);
    bool playerHasAnyRun(int playerId, std::string& outError);

    // End-of-Round ACID Persistence (round_boards + board_placements + runs + trigger)
    bool recordCompletedBoard(
        int runId,
        int roundNumber,
        const std::string& bossModifier,
        int64_t boardScore,
        int64_t bestLineScore,
        const std::array<std::optional<CardInstance>, 9>& grid,
        const std::vector<int>& shatteredRunCardIds,
        int alchemistLedgerScalingBonus,
        int64_t newTotalScore,
        int newGold,
        const std::string& newStatus,   // ACTIVE, WON, LOST
        const std::string& newPhase,    // ROUND, SHOP
        std::string& outError);

    bool advanceShopToNextRound(int runId, int nextRound, int64_t nextTargetScore,
                                std::string& outError);

    // Transactional Shop Operations (ACID + shop_transactions log)
    bool buyCharm(int runId, int roundNum, int charmId, int cost, int slotIndex,
                  int& outRunCharmId, std::string& outError);
    bool sellCharm(int runId, int roundNum, int runCharmId, int refundGold,
                   std::string& outError);
    bool applyStamp(int runId, int roundNum, int runCardId, int stampId, int cost,
                    std::string& outError);
    bool burnCard(int runId, int roundNum, int runCardId, int cost,
                  std::string& outError);
    bool mirrorCard(int runId, int roundNum, int sourceRunCardId, int cost,
                    int& outNewRunCardId, std::string& outError);
    bool buyPatternTome(int runId, int roundNum, int patternId, int cost,
                        std::string& outError);
    bool rerollShop(int runId, int roundNum, int cost, std::string& outError);

    // Leaderboard & Analytics
    std::vector<LeaderboardEntry> loadLeaderboard(int limit, std::string& outError);
    RunBuildDetails loadRunBuildDetails(int runId, std::string& outError);
    PlayerAnalytics loadPlayerAnalytics(int playerId, std::string& outError);

private:
    struct Impl;
    std::unique_ptr<Impl> pimpl_;
};

} // namespace ga