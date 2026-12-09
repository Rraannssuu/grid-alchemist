#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace ga {

enum class Suit : uint8_t {
    SPADES = 0,
    HEARTS = 1,
    DIAMONDS = 2,
    CLUBS = 3
};

struct CardCatalogEntry {
    int cardId = 0;
    Suit suit = Suit::SPADES;
    std::string rankName;
    int rankOrder = 0;
    int pointValue = 0;
};

struct CharmCatalogEntry {
    int charmId = 0;
    std::string name;
    std::string description;
    int cost = 0;
    std::string effectKey;
};

struct StampCatalogEntry {
    int stampId = 0;
    std::string name;
    std::string description;
    int cost = 0;
    std::string effectKey;
};

struct PatternCatalogEntry {
    int patternId = 0;
    std::string patternKey;
    std::string name;
    int baseChips = 0;
    int baseMult = 0;
};

struct DbDeckCardRow {
    int runCardId = 0;
    int cardId = 0;
    int stampId = 0; // 0 if NULL
    bool isDestroyed = false;
};

struct DbRunCharmRow {
    int runCharmId = 0;
    int charmId = 0;
    int slotIndex = 0;
    int scalingBonus = 0;
};

struct DbPatternLevelRow {
    int patternId = 0;
    int level = 1;
};

struct RunStateData {
    int runId = 0;
    int playerId = 0;
    uint64_t seed = 0;
    int currentRound = 1;
    int64_t targetScore = 300;
    int64_t totalScore = 0;
    int gold = 0;
    std::string status = "ACTIVE";   // ACTIVE, WON, LOST
    std::string runPhase = "ROUND";  // ROUND, SHOP

    std::vector<DbDeckCardRow> deckCards;
    std::vector<DbRunCharmRow> charms;
    std::vector<DbPatternLevelRow> patternLevels;
};

struct LeaderboardEntry {
    int runId = 0;
    std::string username;
    int64_t totalScore = 0;
    int roundReached = 0;
    uint64_t seed = 0;
    std::string status;
    int activeCharms = 0;
};

struct RunCharmSummary {
    std::string charmName;
    int scalingBonus = 0;
};

struct RunBoardSummary {
    int roundNumber = 0;
    int64_t boardScore = 0;
    int64_t bestLineScore = 0;
    std::string bossModifier;
};

struct RunBuildDetails {
    std::vector<RunCharmSummary> charms;
    std::vector<std::pair<std::string, int>> patternLevels; // name, level
    std::vector<RunBoardSummary> boards;
};

struct PlayerAnalytics {
    std::string username;
    int64_t highScore = 0;
    int totalWins = 0;
    int totalRuns = 0;
    double avgBoardScore = 0.0;
    int64_t totalGoldSpent = 0;
    std::string favoriteCharm = "None";
    int favoriteCharmCount = 0;
};

struct DbConfig {
    std::string host = "127.0.0.1";
    unsigned int port = 3306;
    std::string user = "alchemist";
    std::string password = "alchemist_dev";
    std::string database = "grid_alchemist";
};

} // namespace ga