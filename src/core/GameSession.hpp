#pragma once
#include "core/Evaluator.hpp"
#include <array>
#include <cstdint>
#include <optional>
#include <random>
#include <string>
#include <vector>

namespace ga {

struct RoundResolutionSummary {
    BoardEvaluation eval;
    bool cleared = false;
    int baseGold = 0;
    int discardBonusGold = 0;
    int interestGold = 0;
    int charmBonusGold = 0;
    int totalGoldEarned = 0;
    std::vector<int> shatteredRunCardIds;
};

enum class ShopItemKind : uint8_t {
    CHARM = 0,
    STAMP,
    BURN_SCROLL,
    MIRROR_SCROLL,
    PATTERN_TOME
};

struct ShopOffering {
    ShopItemKind kind = ShopItemKind::CHARM;
    int catalogId = 0; // charmId, stampId, patternId, or 0 for scrolls
    std::string title;
    std::string description;
    int cost = 0;
    bool purchased = false;
};

class GameSession {
public:
    void loadFromRunState(const RunStateData& state, const CatalogBundle& catalogs);
    void startRound(int roundNum);

    bool canPlaceAt(int gridPos) const;
    bool placeCard(int handIndex, int gridPos);
    bool discardCards(std::vector<int> handIndices);
    bool isBoardFull() const;

    BoardEvaluation previewPlacement(int handIndex, int gridPos) const;
    RoundResolutionSummary resolveRound();

    // Deterministic shop offerings based on (seed, currentRound, rerollCount)
    std::vector<ShopOffering> generateShopOfferings(const CatalogBundle& catalogs, int rerollCount) const;

    // In-memory state sync after DB transaction succeeds
    void onCharmBought(int runCharmId, const CharmCatalogEntry& charm, int slotIndex, int cost);
    void onCharmSold(int runCharmId, int refundGold);
    void onStampApplied(int runCardId, const StampCatalogEntry& stamp, int cost);
    void onCardBurned(int runCardId, int cost);
    void onCardMirrored(int sourceRunCardId, int newRunCardId, int cost);
    void onPatternTomeBought(const PatternCatalogEntry& pat, int cost);
    void onShopRerolled(int cost);

    int firstFreeCharmSlot() const;
    int alchemistLedgerBonus() const;

    // Getters
    int runId() const { return runId_; }
    int playerId() const { return playerId_; }
    uint64_t seed() const { return seed_; }
    int currentRound() const { return currentRound_; }
    int64_t targetScore() const { return targetScore_; }
    int64_t totalRunScore() const { return totalRunScore_; }
    int gold() const { return gold_; }
    int discardsLeft() const { return discardsLeft_; }
    const std::vector<CardInstance>& fullDeck() const { return fullDeck_; }
    std::vector<CardInstance> activeDeckCards() const;
    const std::vector<CardInstance>& hand() const { return hand_; }
    const std::vector<CardInstance>& drawPile() const { return drawPile_; }
    const std::array<std::optional<CardInstance>, 9>& grid() const { return grid_; }
    const EvaluationContext& evalContext() const { return evalCtx_; }

    static int64_t targetForRound(int round);
    static int baseGoldForRound(int round);
    static const char* bossName(BossModifier boss);
    static std::string bossKey(BossModifier boss);
    static CharmType charmTypeFromKey(const std::string& key);
    static StampType stampTypeFromKey(const std::string& key);
    static PatternType patternTypeFromKey(const std::string& key);

private:
    void drawUpToFive();
    void refreshActiveDeckCount();

    int runId_ = 0;
    int playerId_ = 0;
    uint64_t seed_ = 12345;
    std::mt19937_64 rng_{12345};

    int currentRound_ = 1;
    int64_t targetScore_ = 300;
    int64_t totalRunScore_ = 0;
    int gold_ = 0;
    int discardsLeft_ = 2;

    std::vector<CardInstance> fullDeck_;
    std::vector<CardInstance> drawPile_;
    std::vector<CardInstance> hand_;
    std::array<std::optional<CardInstance>, 9> grid_{};
    EvaluationContext evalCtx_;
};

} // namespace ga