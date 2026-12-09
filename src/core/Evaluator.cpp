#include "core/Evaluator.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ga {

namespace {

bool hasCharm(const EvaluationContext& ctx, CharmType t) {
    return std::any_of(ctx.charms.begin(), ctx.charms.end(),
                       [t](const ActiveCharm& c) { return c.type == t; });
}

bool isCornerSlot(int pos) {
    return pos == 0 || pos == 2 || pos == 6 || pos == 8;
}

// Bitmask per suit: S=1, H=2, D=4, C=8
uint8_t getEffectiveSuitMask(const CardInstance& card, int gridPos, const EvaluationContext& ctx) {
    if (card.stamp == StampType::WILD_STAMP ||
        (gridPos == 4 && hasCharm(ctx, CharmType::CENTER_WILD))) {
        return 0b1111;
    }

    uint8_t mask = 1u << static_cast<uint8_t>(card.base.suit);
    if (hasCharm(ctx, CharmType::TWIN_SUNS) && (mask & (0b0010 | 0b0100))) {
        mask |= (0b0010 | 0b0100); // Hearts + Diamonds
    }
    if (hasCharm(ctx, CharmType::SHADOW_PACT) && (mask & (0b0001 | 0b1000))) {
        mask |= (0b0001 | 0b1000); // Spades + Clubs
    }
    return mask;
}

bool matchesRed(uint8_t mask)   { return (mask & 0b0110) != 0; }
bool matchesBlack(uint8_t mask) { return (mask & 0b1001) != 0; }

bool checkColorWave(const std::array<uint8_t, 3>& masks) {
    bool allRed   = matchesRed(masks[0])   && matchesRed(masks[1])   && matchesRed(masks[2]);
    bool allBlack = matchesBlack(masks[0]) && matchesBlack(masks[1]) && matchesBlack(masks[2]);
    bool rbr      = matchesRed(masks[0])   && matchesBlack(masks[1]) && matchesRed(masks[2]);
    bool brb      = matchesBlack(masks[0]) && matchesRed(masks[1])   && matchesBlack(masks[2]);
    return allRed || allBlack || rbr || brb;
}

int getCardPointValueForAlchemy(const CardInstance& card) {
    if (card.stamp == StampType::ZERO_STAMP) return 0;
    return card.base.pointValue;
}

int getSingleTriggerCardChips(const CardInstance& card, const EvaluationContext& ctx) {
    if (card.stamp == StampType::ZERO_STAMP) {
        return 60;
    }
    if (ctx.boss == BossModifier::ROYALTY_BAN &&
        card.base.rankOrder >= 11 &&
        card.stamp == StampType::NONE) {
        return 0;
    }
    return card.base.pointValue;
}

} // namespace

EvaluationContext Evaluator::makeDefaultContext() {
    EvaluationContext ctx;
    auto setPat = [&](PatternType p, int chips, int mult) {
        ctx.patterns[static_cast<size_t>(p)] = {chips, mult, 1};
    };
    setPat(PatternType::PAIR,        15, 1);
    setPat(PatternType::COLOR_WAVE,  20, 1);
    setPat(PatternType::ALCHEMY_15,  35, 2);
    setPat(PatternType::FLUSH,       40, 2);
    setPat(PatternType::ALCHEMY_21,  45, 3);
    setPat(PatternType::RUN,         50, 3);
    setPat(PatternType::ORDERED_RUN, 50, 6);
    setPat(PatternType::TRIPS,       80, 4);
    return ctx;
}

const char* Evaluator::patternName(PatternType p) {
    switch (p) {
        case PatternType::PAIR:        return "Pair";
        case PatternType::COLOR_WAVE:  return "Color Wave";
        case PatternType::ALCHEMY_15:  return "Alchemy 15";
        case PatternType::FLUSH:       return "Flush";
        case PatternType::ALCHEMY_21:  return "Alchemy 21";
        case PatternType::RUN:         return "Run";
        case PatternType::ORDERED_RUN: return "Ordered Run";
        case PatternType::TRIPS:       return "Trips";
        default:                       return "Unknown";
    }
}

LineResult Evaluator::evaluateLine(
    int lineIndex,
    const std::array<std::optional<CardInstance>, 9>& grid,
    const EvaluationContext& ctx)
{
    LineResult res;
    res.lineIndex = lineIndex;
    res.slots = LINES[lineIndex];

    // Boss: Broken Compass disables diagonals (lines 6 & 7)
    if (ctx.boss == BossModifier::BROKEN_COMPASS && (lineIndex == 6 || lineIndex == 7)) {
        res.disabledByBoss = true;
        return res;
    }

    // Check if Cursed Center blocks Slot 4 on this line
    bool blockedCenter = (ctx.boss == BossModifier::CURSED_CENTER) &&
                         (res.slots[0] == 4 || res.slots[1] == 4 || res.slots[2] == 4);

    // Sum raw card chips + per-card charm/stamp bonuses
    bool allPresent = true;
    int cardChips = 0;
    int charmChips = 0;
    int charmMult = 0;
    double multFactor = 1.0;

    bool hasCornerstone = hasCharm(ctx, CharmType::CORNERSTONE);
    bool hasOddity      = hasCharm(ctx, CharmType::ODDITY);
    bool hasEvenKeel    = hasCharm(ctx, CharmType::EVEN_KEEL);

    for (int pos : res.slots) {
        if (ctx.boss == BossModifier::CURSED_CENTER && pos == 4) {
            allPresent = false;
            continue;
        }
        if (!grid[pos].has_value()) {
            allPresent = false;
            continue;
        }

        const CardInstance& c = *grid[pos];
        int triggers = 1;
        if (c.stamp == StampType::ECHO_STAMP) triggers *= 2;
        if (hasCornerstone && isCornerSlot(pos)) triggers *= 2;

        cardChips += getSingleTriggerCardChips(c, ctx) * triggers;

        // Stamp & per-card Charm effects (Echo Stamp re-triggers Stamp effects)
        int stampTriggers = (c.stamp == StampType::ECHO_STAMP) ? 2 : 1;
        if (c.stamp == StampType::PRISM_STAMP) {
            for (int t = 0; t < stampTriggers; ++t) {
                multFactor *= 1.5;
            }
        }
        if (hasOddity && (c.base.rankOrder % 2 == 1)) {
            charmMult += 2;
        }
        if (hasEvenKeel && (c.base.rankOrder % 2 == 0)) {
            charmChips += 25;
        }
    }

    // Alchemist's Ledger scaling chips
    for (const auto& ch : ctx.charms) {
        if (ch.type == CharmType::ALCHEMIST_LEDGER) {
            charmChips += ch.scalingBonus;
        }
    }

    // Minimalist x2 mult
    if (hasCharm(ctx, CharmType::MINIMALIST) && ctx.activeDeckSize <= 40) {
        multFactor *= 2.0;
    }

    // Pattern detection only occurs if all 3 cards exist and line isn't blocked by Stone Tile
    if (allPresent && !blockedCenter) {
        const CardInstance& c0 = *grid[res.slots[0]];
        const CardInstance& c1 = *grid[res.slots[1]];
        const CardInstance& c2 = *grid[res.slots[2]];

        int r0 = c0.base.rankOrder;
        int r1 = c1.base.rankOrder;
        int r2 = c2.base.rankOrder;

        // 1. Trips vs Pair (mutually exclusive)
        if (r0 == r1 && r1 == r2) {
            res.triggeredPatterns.push_back(PatternType::TRIPS);
        } else if (r0 == r1 || r1 == r2 || r0 == r2) {
            res.triggeredPatterns.push_back(PatternType::PAIR);
        }

        // 2. Color Wave
        std::array<uint8_t, 3> masks = {
            getEffectiveSuitMask(c0, res.slots[0], ctx),
            getEffectiveSuitMask(c1, res.slots[1], ctx),
            getEffectiveSuitMask(c2, res.slots[2], ctx)
        };
        if (ctx.boss != BossModifier::MONOCHROME_CURSE && checkColorWave(masks)) {
            res.triggeredPatterns.push_back(PatternType::COLOR_WAVE);
        }

        // 3. Flush
        if ((masks[0] & masks[1] & masks[2]) != 0) {
            res.triggeredPatterns.push_back(PatternType::FLUSH);
        }

        // 4. Alchemy 15 / 21
        int alchSum = getCardPointValueForAlchemy(c0) +
                      getCardPointValueForAlchemy(c1) +
                      getCardPointValueForAlchemy(c2);
        if (alchSum == 15) res.triggeredPatterns.push_back(PatternType::ALCHEMY_15);
        if (alchSum == 21) res.triggeredPatterns.push_back(PatternType::ALCHEMY_21);

        // 5. Ordered Run vs Run (mutually exclusive)
        bool asc  = (r0 + 1 == r1 && r1 + 1 == r2);
        bool desc = (r0 - 1 == r1 && r1 - 1 == r2);
        if (asc || desc) {
            res.triggeredPatterns.push_back(PatternType::ORDERED_RUN);
        } else {
            std::array<int, 3> sorted = {r0, r1, r2};
            std::sort(sorted.begin(), sorted.end());
            if (sorted[0] + 1 == sorted[1] && sorted[1] + 1 == sorted[2]) {
                res.triggeredPatterns.push_back(PatternType::RUN);
            }
        }
    }

    int patternChips = 0;
    int patternMult = 0;
    int patternRetriggers = (lineIndex <= 2 && hasCharm(ctx, CharmType::ECHO_CHAMBER)) ? 2 : 1;

    for (PatternType p : res.triggeredPatterns) {
        const auto& info = ctx.patterns[static_cast<size_t>(p)];
        int lvlBonusChips = (info.level - 1) * 20;
        int lvlBonusMult  = (info.level - 1) * 1;
        patternChips += (info.baseChips + lvlBonusChips) * patternRetriggers;
        patternMult  += (info.baseMult  + lvlBonusMult)  * patternRetriggers;
    }

    res.totalChips = cardChips + charmChips + patternChips;
    res.additiveMult = 1 + charmMult + patternMult;
    res.multiplicativeMult = multFactor;
    res.finalScore = static_cast<int64_t>(
        std::llround(static_cast<double>(res.totalChips) * res.additiveMult * res.multiplicativeMult));

    return res;
}

BoardEvaluation Evaluator::evaluateBoard(
    const std::array<std::optional<CardInstance>, 9>& grid,
    const EvaluationContext& ctx)
{
    BoardEvaluation eval;
    for (int i = 0; i < 8; ++i) {
        eval.lines[i] = evaluateLine(i, grid, ctx);
        eval.totalScore += eval.lines[i].finalScore;
        eval.bestLineScore = std::max(eval.bestLineScore, eval.lines[i].finalScore);

        for (PatternType p : eval.lines[i].triggeredPatterns) {
            if (p == PatternType::RUN || p == PatternType::ORDERED_RUN) {
                ++eval.runsTriggeredCount;
            }
            if (p == PatternType::ALCHEMY_15 || p == PatternType::ALCHEMY_21) {
                ++eval.alchemyTriggeredCount;
            }
        }
    }
    return eval;
}

} // namespace ga