#include "core/GameSession.hpp"
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>

namespace ga {

int64_t GameSession::targetForRound(int round) {
    static constexpr std::array<int64_t, 9> targets = {
        300, 550, 900, 1500, 2400, 3800, 6000, 9500, 15000
    };
    if (round >= 1 && round <= 9) return targets[round - 1];
    double scaled = 15000.0 * std::pow(1.55, round - 9);
    return static_cast<int64_t>(std::llround(scaled / 100.0) * 100);
}

int GameSession::baseGoldForRound(int round) {
    static constexpr std::array<int, 9> rewards = {5, 6, 9, 7, 8, 11, 9, 10, 15};
    if (round >= 1 && round <= 9) return rewards[round - 1];
    return 12 + (round - 9);
}

const char* GameSession::bossName(BossModifier boss) {
    switch (boss) {
        case BossModifier::BROKEN_COMPASS:   return "The Broken Compass (No Diagonals)";
        case BossModifier::CURSED_CENTER:    return "The Cursed Center (Slot 4 Blocked)";
        case BossModifier::ROYALTY_BAN:      return "Royalty Ban (J/Q/K = 0 Chips)";
        case BossModifier::MONOCHROME_CURSE: return "Monochrome Curse (No Color Wave)";
        case BossModifier::HEAVY_TAX:        return "Heavy Tax (0 Discards)";
        default:                             return "None";
    }
}

std::string GameSession::bossKey(BossModifier boss) {
    switch (boss) {
        case BossModifier::BROKEN_COMPASS:   return "BROKEN_COMPASS";
        case BossModifier::CURSED_CENTER:    return "CURSED_CENTER";
        case BossModifier::ROYALTY_BAN:      return "ROYALTY_BAN";
        case BossModifier::MONOCHROME_CURSE: return "MONOCHROME_CURSE";
        case BossModifier::HEAVY_TAX:        return "HEAVY_TAX";
        default:                             return "";
    }
}

CharmType GameSession::charmTypeFromKey(const std::string& key) {
    if (key == "CORNERSTONE")      return CharmType::CORNERSTONE;
    if (key == "CENTER_WILD")      return CharmType::CENTER_WILD;
    if (key == "TWIN_SUNS")        return CharmType::TWIN_SUNS;
    if (key == "SHADOW_PACT")      return CharmType::SHADOW_PACT;
    if (key == "ODDITY")           return CharmType::ODDITY;
    if (key == "EVEN_KEEL")        return CharmType::EVEN_KEEL;
    if (key == "ALCHEMIST_LEDGER") return CharmType::ALCHEMIST_LEDGER;
    if (key == "ECHO_CHAMBER")     return CharmType::ECHO_CHAMBER;
    if (key == "GOLDEN_RATIO")     return CharmType::GOLDEN_RATIO;
    return CharmType::MINIMALIST;
}

StampType GameSession::stampTypeFromKey(const std::string& key) {
    if (key == "GOLD_STAMP")  return StampType::GOLD_STAMP;
    if (key == "ECHO_STAMP")  return StampType::ECHO_STAMP;
    if (key == "PRISM_STAMP") return StampType::PRISM_STAMP;
    if (key == "WILD_STAMP")  return StampType::WILD_STAMP;
    if (key == "ZERO_STAMP")  return StampType::ZERO_STAMP;
    return StampType::NONE;
}

PatternType GameSession::patternTypeFromKey(const std::string& key) {
    if (key == "PAIR")        return PatternType::PAIR;
    if (key == "COLOR_WAVE")  return PatternType::COLOR_WAVE;
    if (key == "ALCHEMY_15")  return PatternType::ALCHEMY_15;
    if (key == "FLUSH")       return PatternType::FLUSH;
    if (key == "ALCHEMY_21")  return PatternType::ALCHEMY_21;
    if (key == "RUN")         return PatternType::RUN;
    if (key == "ORDERED_RUN") return PatternType::ORDERED_RUN;
    return PatternType::TRIPS;
}

void GameSession::loadFromRunState(const RunStateData& state, const CatalogBundle& catalogs) {
    runId_ = state.runId;
    playerId_ = state.playerId;
    seed_ = state.seed;
    currentRound_ = state.currentRound;
    targetScore_ = state.targetScore;
    totalRunScore_ = state.totalScore;
    gold_ = state.gold;

    std::unordered_map<int, CardCatalogEntry> cardMap;
    for (const auto& c : catalogs.cards) cardMap[c.cardId] = c;

    std::unordered_map<int, StampType> stampMap;
    for (const auto& s : catalogs.stamps) stampMap[s.stampId] = stampTypeFromKey(s.effectKey);

    std::unordered_map<int, CharmType> charmMap;
    for (const auto& ch : catalogs.charms) charmMap[ch.charmId] = charmTypeFromKey(ch.effectKey);

    std::unordered_map<int, PatternType> patMap;
    for (const auto& p : catalogs.patterns) patMap[p.patternId] = patternTypeFromKey(p.patternKey);

    fullDeck_.clear();
    for (const auto& row : state.deckCards) {
        if (row.isDestroyed) continue;
        CardInstance inst;
        inst.runCardId = row.runCardId;
        inst.base = cardMap[row.cardId];
        inst.stamp = (row.stampId > 0) ? stampMap[row.stampId] : StampType::NONE;
        inst.isDestroyed = false;
        fullDeck_.push_back(inst);
    }

    evalCtx_ = Evaluator::makeDefaultContext();
    evalCtx_.charms.clear();
    for (const auto& chRow : state.charms) {
        ActiveCharm ac;
        ac.runCharmId = chRow.runCharmId;
        ac.charmId = chRow.charmId;
        ac.slotIndex = chRow.slotIndex;
        ac.type = charmMap[chRow.charmId];
        ac.scalingBonus = chRow.scalingBonus;
        evalCtx_.charms.push_back(ac);
    }

    for (const auto& pl : state.patternLevels) {
        auto it = patMap.find(pl.patternId);
        if (it != patMap.end()) {
            evalCtx_.patterns[static_cast<size_t>(it->second)].level = pl.level;
        }
    }

    refreshActiveDeckCount();
    if (state.runPhase == "ROUND") {
        startRound(state.currentRound);
    }
}

void GameSession::startRound(int roundNum) {
    currentRound_ = roundNum;
    targetScore_ = targetForRound(roundNum);
    grid_.fill(std::nullopt);
    hand_.clear();

    // Deterministic per-round RNG so resuming mid-round matches seed cleanly
    uint64_t roundSeed = seed_ ^ (static_cast<uint64_t>(roundNum) * 0x9e3779b97f4a7c15ULL);
    rng_.seed(roundSeed);

    if (roundNum % 3 == 0) {
        std::uniform_int_distribution<int> bossDist(1, 5);
        evalCtx_.boss = static_cast<BossModifier>(bossDist(rng_));
    } else {
        evalCtx_.boss = BossModifier::NONE;
    }

    discardsLeft_ = (evalCtx_.boss == BossModifier::HEAVY_TAX) ? 0 : 2;

    drawPile_.clear();
    for (const auto& c : fullDeck_) {
        if (!c.isDestroyed) drawPile_.push_back(c);
    }
    refreshActiveDeckCount();
    std::shuffle(drawPile_.begin(), drawPile_.end(), rng_);

    drawUpToFive();
}

void GameSession::drawUpToFive() {
    while (hand_.size() < 5 && !drawPile_.empty()) {
        hand_.push_back(drawPile_.back());
        drawPile_.pop_back();
    }
}

void GameSession::refreshActiveDeckCount() {
    int count = 0;
    for (const auto& c : fullDeck_) {
        if (!c.isDestroyed) ++count;
    }
    evalCtx_.activeDeckSize = count;
}

bool GameSession::canPlaceAt(int gridPos) const {
    if (gridPos < 0 || gridPos >= 9) return false;
    if (evalCtx_.boss == BossModifier::CURSED_CENTER && gridPos == 4) return false;
    return !grid_[gridPos].has_value();
}

bool GameSession::placeCard(int handIndex, int gridPos) {
    if (handIndex < 0 || handIndex >= static_cast<int>(hand_.size())) return false;
    if (!canPlaceAt(gridPos)) return false;

    CardInstance placed = hand_[handIndex];
    if (placed.stamp == StampType::GOLD_STAMP) {
        gold_ += 3;
    }

    grid_[gridPos] = placed;
    hand_.erase(hand_.begin() + handIndex);
    drawUpToFive();
    return true;
}

bool GameSession::discardCards(std::vector<int> handIndices) {
    if (discardsLeft_ <= 0 || handIndices.empty() || handIndices.size() > 3) return false;

    std::sort(handIndices.begin(), handIndices.end());
    handIndices.erase(std::unique(handIndices.begin(), handIndices.end()), handIndices.end());
    for (int idx : handIndices) {
        if (idx < 0 || idx >= static_cast<int>(hand_.size())) return false;
    }
    for (auto it = handIndices.rbegin(); it != handIndices.rend(); ++it) {
        hand_.erase(hand_.begin() + *it);
    }
    --discardsLeft_;
    drawUpToFive();
    return true;
}

bool GameSession::isBoardFull() const {
    for (int i = 0; i < 9; ++i) {
        if (evalCtx_.boss == BossModifier::CURSED_CENTER && i == 4) continue;
        if (!grid_[i].has_value()) return false;
    }
    return true;
}

BoardEvaluation GameSession::previewPlacement(int handIndex, int gridPos) const {
    if (handIndex < 0 || handIndex >= static_cast<int>(hand_.size()) || !canPlaceAt(gridPos)) {
        return Evaluator::evaluateBoard(grid_, evalCtx_);
    }
    auto simGrid = grid_;
    simGrid[gridPos] = hand_[handIndex];
    return Evaluator::evaluateBoard(simGrid, evalCtx_);
}

RoundResolutionSummary GameSession::resolveRound() {
    RoundResolutionSummary summary;
    summary.eval = Evaluator::evaluateBoard(grid_, evalCtx_);
    summary.cleared = (summary.eval.totalScore >= targetScore_);

    totalRunScore_ += summary.eval.totalScore;

    if (summary.eval.alchemyTriggeredCount > 0) {
        for (auto& ch : evalCtx_.charms) {
            if (ch.type == CharmType::ALCHEMIST_LEDGER) {
                ch.scalingBonus += 10 * summary.eval.alchemyTriggeredCount;
            }
        }
    }

    if (summary.cleared) {
        summary.baseGold = baseGoldForRound(currentRound_);
        summary.discardBonusGold = discardsLeft_;
        summary.interestGold = std::min(5, gold_ / 5);

        for (const auto& ch : evalCtx_.charms) {
            if (ch.type == CharmType::GOLDEN_RATIO) {
                summary.charmBonusGold += summary.eval.runsTriggeredCount;
            }
        }
        summary.totalGoldEarned = summary.baseGold + summary.discardBonusGold +
                                  summary.interestGold + summary.charmBonusGold;
        gold_ += summary.totalGoldEarned;
    }

    std::uniform_real_distribution<double> shatterRoll(0.0, 1.0);
    for (const auto& slot : grid_) {
        if (slot.has_value() && slot->stamp == StampType::PRISM_STAMP) {
            if (shatterRoll(rng_) < 0.25) {
                for (auto& deckCard : fullDeck_) {
                    if (deckCard.runCardId == slot->runCardId) {
                        deckCard.isDestroyed = true;
                        summary.shatteredRunCardIds.push_back(deckCard.runCardId);
                        break;
                    }
                }
            }
        }
    }
    refreshActiveDeckCount();
    return summary;
}

std::vector<ShopOffering> GameSession::generateShopOfferings(
    const CatalogBundle& catalogs, int rerollCount) const
{
    std::vector<ShopOffering> items;
    uint64_t shopSeed = seed_ ^
                        (static_cast<uint64_t>(currentRound_) * 0xbf58476d1ce4e5b9ULL) ^
                        (static_cast<uint64_t>(rerollCount + 1) * 0x94d049bb133111ebULL);
    std::mt19937_64 sRng(shopSeed);

    // 1. Pick 2 random Charms (preferring unowned)
    std::unordered_set<int> ownedCharms;
    for (const auto& ch : evalCtx_.charms) ownedCharms.insert(ch.charmId);

    std::vector<CharmCatalogEntry> charmPool;
    for (const auto& c : catalogs.charms) {
        if (!ownedCharms.count(c.charmId)) charmPool.push_back(c);
    }
    if (charmPool.size() < 2) charmPool = catalogs.charms;
    std::shuffle(charmPool.begin(), charmPool.end(), sRng);
    for (size_t i = 0; i < std::min<size_t>(2, charmPool.size()); ++i) {
        items.push_back({
            ShopItemKind::CHARM, charmPool[i].charmId,
            charmPool[i].name, charmPool[i].description, charmPool[i].cost, false
        });
    }

    // 2. Pick 2 items from Stamps + Scrolls
    std::vector<ShopOffering> modPool;
    for (const auto& st : catalogs.stamps) {
        modPool.push_back({ShopItemKind::STAMP, st.stampId, st.name, st.description, st.cost, false});
    }
    modPool.push_back({
        ShopItemKind::BURN_SCROLL, 0, "Burn Scroll",
        "Permanently remove 1 card from your deck.", 4, false
    });
    modPool.push_back({
        ShopItemKind::MIRROR_SCROLL, 0, "Mirror Scroll",
        "Duplicate 1 card in your deck (keeps Stamp!).", 7, false
    });
    std::shuffle(modPool.begin(), modPool.end(), sRng);
    for (size_t i = 0; i < std::min<size_t>(2, modPool.size()); ++i) {
        items.push_back(modPool[i]);
    }

    // 3. Pick 1 Pattern Tome
    if (!catalogs.patterns.empty()) {
        std::uniform_int_distribution<size_t> pDist(0, catalogs.patterns.size() - 1);
        const auto& pat = catalogs.patterns[pDist(sRng)];
        items.push_back({
            ShopItemKind::PATTERN_TOME, pat.patternId,
            pat.name + " Tome",
            "Upgrade " + pat.name + " (+20 Chips, +1 Mult).",
            4, false
        });
    }

    return items;
}

int GameSession::firstFreeCharmSlot() const {
    std::array<bool, 5> used{};
    for (const auto& ch : evalCtx_.charms) {
        if (ch.slotIndex >= 0 && ch.slotIndex < 5) used[ch.slotIndex] = true;
    }
    for (int i = 0; i < 5; ++i) {
        if (!used[i]) return i;
    }
    return 0; // Fallback so DB trg_limit_charms can also demonstrate enforcement if attempted
}

int GameSession::alchemistLedgerBonus() const {
    for (const auto& ch : evalCtx_.charms) {
        if (ch.type == CharmType::ALCHEMIST_LEDGER) return ch.scalingBonus;
    }
    return 0;
}

void GameSession::onCharmBought(int runCharmId, const CharmCatalogEntry& charm, int slotIndex, int cost) {
    gold_ -= cost;
    ActiveCharm ac;
    ac.runCharmId = runCharmId;
    ac.charmId = charm.charmId;
    ac.slotIndex = slotIndex;
    ac.type = charmTypeFromKey(charm.effectKey);
    evalCtx_.charms.push_back(ac);
}

void GameSession::onCharmSold(int runCharmId, int refundGold) {
    gold_ += refundGold;
    auto& ch = evalCtx_.charms;
    ch.erase(std::remove_if(ch.begin(), ch.end(),
                            [runCharmId](const ActiveCharm& c) { return c.runCharmId == runCharmId; }),
             ch.end());
}

void GameSession::onStampApplied(int runCardId, const StampCatalogEntry& stamp, int cost) {
    gold_ -= cost;
    StampType st = stampTypeFromKey(stamp.effectKey);
    for (auto& c : fullDeck_) {
        if (c.runCardId == runCardId) {
            c.stamp = st;
            break;
        }
    }
}

void GameSession::onCardBurned(int runCardId, int cost) {
    gold_ -= cost;
    for (auto& c : fullDeck_) {
        if (c.runCardId == runCardId) {
            c.isDestroyed = true;
            break;
        }
    }
    refreshActiveDeckCount();
}

void GameSession::onCardMirrored(int sourceRunCardId, int newRunCardId, int cost) {
    gold_ -= cost;
    for (const auto& c : fullDeck_) {
        if (c.runCardId == sourceRunCardId) {
            CardInstance copy = c;
            copy.runCardId = newRunCardId;
            fullDeck_.push_back(copy);
            break;
        }
    }
    refreshActiveDeckCount();
}

void GameSession::onPatternTomeBought(const PatternCatalogEntry& pat, int cost) {
    gold_ -= cost;
    PatternType pt = patternTypeFromKey(pat.patternKey);
    evalCtx_.patterns[static_cast<size_t>(pt)].level += 1;
}

void GameSession::onShopRerolled(int cost) {
    gold_ -= cost;
}

std::vector<CardInstance> GameSession::activeDeckCards() const {
    std::vector<CardInstance> active;
    for (const auto& c : fullDeck_) {
        if (!c.isDestroyed) active.push_back(c);
    }
    std::sort(active.begin(), active.end(), [](const CardInstance& a, const CardInstance& b) {
        if (a.base.suit != b.base.suit) return a.base.suit < b.base.suit;
        return a.base.rankOrder < b.base.rankOrder;
    });
    return active;
}

} // namespace ga