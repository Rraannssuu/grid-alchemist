#pragma once
#include "core/Types.hpp"
#include <array>
#include <optional>
#include <string>
#include <vector>

namespace ga {

enum class StampType : uint8_t {
    NONE = 0,
    GOLD_STAMP,
    ECHO_STAMP,
    PRISM_STAMP,
    WILD_STAMP,
    ZERO_STAMP
};

enum class CharmType : uint8_t {
    CORNERSTONE = 0,
    CENTER_WILD,
    TWIN_SUNS,
    SHADOW_PACT,
    ODDITY,
    EVEN_KEEL,
    ALCHEMIST_LEDGER,
    ECHO_CHAMBER,
    GOLDEN_RATIO,
    MINIMALIST
};

enum class PatternType : uint8_t {
    PAIR = 0,
    COLOR_WAVE,
    ALCHEMY_15,
    FLUSH,
    ALCHEMY_21,
    RUN,
    ORDERED_RUN,
    TRIPS,
    COUNT
};

enum class BossModifier : uint8_t {
    NONE = 0,
    BROKEN_COMPASS,    // Diagonals score 0
    CURSED_CENTER,     // Slot 4 blocked by Stone Tile
    ROYALTY_BAN,       // J/Q/K without Stamp give 0 chips
    MONOCHROME_CURSE,  // Color Wave cannot trigger
    HEAVY_TAX          // 0 Discards allowed
};

struct CardInstance {
    int runCardId = 0;
    CardCatalogEntry base;
    StampType stamp = StampType::NONE;
    bool isDestroyed = false;
};

// Replace struct ActiveCharm in src/core/GameTypes.hpp with:
struct ActiveCharm {
    int runCharmId = 0;
    int charmId = 0;
    int slotIndex = 0;
    CharmType type = CharmType::CORNERSTONE;
    int scalingBonus = 0;
};

struct CatalogBundle {
    std::vector<CardCatalogEntry> cards;
    std::vector<CharmCatalogEntry> charms;
    std::vector<StampCatalogEntry> stamps;
    std::vector<PatternCatalogEntry> patterns;
};

struct PatternLevelInfo {
    int baseChips = 0;
    int baseMult = 0;
    int level = 1; // Level L adds +(L-1)*20 Chips, +(L-1)*1 Mult
};

struct LineResult {
    int lineIndex = 0; // 0..2 Rows, 3..5 Cols, 6..7 Diagonals
    std::array<int, 3> slots{};
    std::vector<PatternType> triggeredPatterns;
    int totalChips = 0;
    int additiveMult = 1;
    double multiplicativeMult = 1.0;
    int64_t finalScore = 0;
    bool disabledByBoss = false;
};

struct BoardEvaluation {
    std::array<LineResult, 8> lines{};
    int64_t totalScore = 0;
    int64_t bestLineScore = 0;
    int runsTriggeredCount = 0;      // For Golden Ratio charm
    int alchemyTriggeredCount = 0;   // For Alchemist's Ledger scaling
};

struct EvaluationContext {
    std::vector<ActiveCharm> charms;
    std::array<PatternLevelInfo, static_cast<size_t>(PatternType::COUNT)> patterns{};
    BossModifier boss = BossModifier::NONE;
    int activeDeckSize = 52;
};

} // namespace ga