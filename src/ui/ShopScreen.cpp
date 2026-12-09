#include "ui/ShopScreen.hpp"
#include "ui/UiHelpers.hpp"
#include "raylib.h"
#include <algorithm>

namespace ga {

namespace {
const CharmCatalogEntry* findCharm(const CatalogBundle& cat, int id) {
    for (const auto& c : cat.charms) if (c.charmId == id) return &c;
    return nullptr;
}
const StampCatalogEntry* findStamp(const CatalogBundle& cat, int id) {
    for (const auto& s : cat.stamps) if (s.stampId == id) return &s;
    return nullptr;
}
const PatternCatalogEntry* findPattern(const CatalogBundle& cat, int id) {
    for (const auto& p : cat.patterns) if (p.patternId == id) return &p;
    return nullptr;
}
} // namespace

void ShopScreen::enterShop(const GameSession& session, const CatalogBundle& catalogs) {
    rerollCount_ = 0;
    offerings_ = session.generateShopOfferings(catalogs, rerollCount_);
    statusBanner_ = "Hover any Charm or Offering to inspect its effect.";
    statusIsError_ = false;
    pickMode_ = DeckPickMode::NONE;
    pendingOfferingIndex_ = -1;
}

ShopResult ShopScreen::updateAndDraw(GameSession& session, DatabaseManager& db,
                                     const CatalogBundle& catalogs, const CardAtlas& atlas,
                                     bool fourColorMode,
                                     VfxManager* vfx, SoundEffects* sfx) {
    ui::drawFullWidthTopBar(74.0f);
    ui::drawText("THE ALCHEMIST'S SHOP", 28, 20, 30, GOLD);
    ui::drawText(TextFormat("ROUND %d CLEARED", session.currentRound()), 455, 26, 19, LIGHTGRAY);
    ui::drawText(TextFormat("GOLD: $%d", session.gold()), 690, 23, 24, YELLOW);
    ui::drawText(TextFormat("DECK: %d", session.evalContext().activeDeckSize), 880, 25, 20, SKYBLUE);

    if (pickMode_ == DeckPickMode::NONE) {
        if (ui::drawButton({1055, 16, 200, 42}, "Next Round ->", {32, 112, 68, 255}, {44, 148, 88, 255}, 19)) {
            int nextRound = session.currentRound() + 1;
            int64_t nextTarget = GameSession::targetForRound(nextRound);
            std::string err;
            if (db.advanceShopToNextRound(session.runId(), nextRound, nextTarget, err)) {
                session.startRound(nextRound);
                return ShopResult::NEXT_ROUND;
            }
            statusBanner_ = "DB Error: " + err;
            statusIsError_ = true;
        }
    }

    Vector2 mouse = ui::mousePos();
    ui::TooltipData hoverTip;

    // Active Charms Bar
    ui::drawText("EQUIPPED CHARMS (Hover to inspect | Sell for 50%):", 30, 92, 17, LIGHTGRAY);
    const auto& owned = session.evalContext().charms;
    for (int slot = 0; slot < 5; ++slot) {
        Rectangle box{30.0f + slot * 246.0f, 120.0f, 234.0f, 92.0f};
        const ActiveCharm* slotted = nullptr;
        for (const auto& ch : owned) {
            if (ch.slotIndex == slot) { slotted = &ch; break; }
        }
        bool hov = (slotted != nullptr) && (pickMode_ == DeckPickMode::NONE) && CheckCollisionPointRec(mouse, box);

        ui::drawAlchemyPanel(box, hov ? GOLD : (slotted ? Color{155, 130, 62, 255} : Color{55, 68, 88, 255}),
                             hov ? Color{30, 38, 54, 248} : Color{18, 24, 34, 240});

        if (slotted) {
            const auto* catCharm = findCharm(catalogs, slotted->charmId);
            std::string title = catCharm ? catCharm->name : "Charm";
            int refund = catCharm ? (catCharm->cost / 2) : 2;
            ui::drawText(title.c_str(), static_cast<int>(box.x + 14), static_cast<int>(box.y + 12), 17, GOLD);
            if (slotted->scalingBonus > 0) {
                ui::drawText(TextFormat("Bonus: +%d Chips", slotted->scalingBonus),
                             static_cast<int>(box.x + 14), static_cast<int>(box.y + 38), 14, SKYBLUE);
            } else {
                ui::drawText("Passive Relic", static_cast<int>(box.x + 14), static_cast<int>(box.y + 38), 14, GRAY);
            }

            if (hov && catCharm) {
                hoverTip.active = true;
                hoverTip.title = catCharm->name;
                hoverTip.subtitle = slotted->scalingBonus > 0
                    ? TextFormat("Equipped (Sell: +$%d) | Bonus: +%d Chips", refund, slotted->scalingBonus)
                    : TextFormat("Equipped Charm (Sell value: +$%d)", refund);
                hoverTip.body = catCharm->description;
                hoverTip.accent = GOLD;
            }

            if (pickMode_ == DeckPickMode::NONE &&
                ui::drawButton({box.x + 122, box.y + 54, 100, 28}, TextFormat("Sell +$%d", refund),
                               {115, 45, 45, 255}, {150, 58, 58, 255}, 14)) {
                std::string err;
                if (db.sellCharm(session.runId(), session.currentRound(), slotted->runCharmId, refund, err)) {
                    session.onCharmSold(slotted->runCharmId, refund);
                    if (sfx) sfx->playCoin();
                    if (vfx) vfx->spawn("coin_collect", {box.x + box.width * 0.5f, box.y + 40.0f}, 1.3f);
                    statusBanner_ = "Sold " + title + " for $" + std::to_string(refund);
                    statusIsError_ = false;
                } else {
                    statusBanner_ = err;
                    statusIsError_ = true;
                }
            }
        } else {
            ui::drawTextCentered("[ Empty Slot ]", box.x + box.width * 0.5f,
                                 static_cast<int>(box.y + 38), 15, GRAY);
        }
    }

    bool justOpenedPicker = false;

    // Shop Offerings
    ui::drawText("ALCHEMIST WARES (Hover any pedestal for details):", 30, 236, 19, GOLD);
    for (int i = 0; i < static_cast<int>(offerings_.size()); ++i) {
        auto& item = offerings_[i];
        Rectangle card{30.0f + i * 246.0f, 270.0f, 234.0f, 290.0f};
        float cx = card.x + card.width * 0.5f;
        bool hov = !item.purchased && (pickMode_ == DeckPickMode::NONE) && CheckCollisionPointRec(mouse, card);

        const char* kindBanner = "PASSIVE CHARM";
        Color kindCol = GOLD;
        if (item.kind == ShopItemKind::STAMP)              { kindBanner = "CARD STAMP";    kindCol = SKYBLUE; }
        else if (item.kind == ShopItemKind::BURN_SCROLL)   { kindBanner = "BURN SCROLL";   kindCol = RED; }
        else if (item.kind == ShopItemKind::MIRROR_SCROLL) { kindBanner = "MIRROR SCROLL"; kindCol = MAGENTA; }
        else if (item.kind == ShopItemKind::PATTERN_TOME)  { kindBanner = "PATTERN TOME";  kindCol = LIME; }

        ui::drawAlchemyPanel(card, item.purchased ? DARKGRAY : (hov ? GOLD : kindCol),
                             item.purchased ? Color{18, 20, 28, 235}
                                            : (hov ? Color{28, 36, 52, 248} : Color{20, 26, 38, 245}));

        DrawRectangleRounded({card.x + 8, card.y + 8, card.width - 16, 26}, 0.25f, 4,
                             item.purchased ? Color{30, 32, 40, 255} : Fade(kindCol, 0.20f));
        ui::drawTextCentered(kindBanner, cx, static_cast<int>(card.y + 14), 13, item.purchased ? GRAY : kindCol);

        Vector2 iconCenter{cx, card.y + 84.0f};
        DrawCircleV(iconCenter, 30.0f, Fade(kindCol, 0.14f));
        DrawCircleLinesV(iconCenter, 30.0f, Fade(kindCol, 0.72f));
        if (item.kind == ShopItemKind::CHARM) {
            DrawPolyLines(iconCenter, 6, 21.0f, 30.0f, GOLD);
            ui::drawTextCentered("C", iconCenter.x, static_cast<int>(iconCenter.y - 12), 24, GOLD);
        } else if (item.kind == ShopItemKind::STAMP) {
            DrawRectangleLines(static_cast<int>(iconCenter.x - 13), static_cast<int>(iconCenter.y - 13), 26, 26, SKYBLUE);
            ui::drawTextCentered("S", iconCenter.x, static_cast<int>(iconCenter.y - 12), 24, SKYBLUE);
        } else if (item.kind == ShopItemKind::PATTERN_TOME) {
            DrawPolyLines(iconCenter, 4, 21.0f, 0.0f, LIME);
            ui::drawTextCentered("T", iconCenter.x, static_cast<int>(iconCenter.y - 12), 24, LIME);
        } else {
            DrawPolyLines(iconCenter, 5, 21.0f, 0.0f, kindCol);
            ui::drawTextCentered(item.kind == ShopItemKind::BURN_SCROLL ? "B" : "M",
                                 iconCenter.x, static_cast<int>(iconCenter.y - 12), 24, kindCol);
        }

        ui::drawTextCentered(item.title.c_str(), cx, static_cast<int>(card.y + 128), 17, WHITE);

        std::string desc = item.description;
        int lineY = static_cast<int>(card.y + 158);
        for (int ln = 0; ln < 2 && !desc.empty(); ++ln) {
            size_t take = std::min<size_t>(24, desc.size());
            if (take < desc.size()) {
                size_t sp = desc.rfind(' ', take);
                if (sp != std::string::npos && sp > 10) take = sp;
            }
            std::string part = desc.substr(0, take);
            if (ln == 1 && desc.size() > take) part += "...";
            ui::drawTextCentered(part.c_str(), cx, lineY, 13, LIGHTGRAY);
            desc.erase(0, take + (take < desc.size() && desc[take] == ' ' ? 1 : 0));
            lineY += 18;
        }

        if (hov) {
            hoverTip.active = true;
            hoverTip.title = item.title;
            hoverTip.subtitle = TextFormat("%s  |  Cost: $%d", kindBanner, item.cost);
            hoverTip.body = item.description;
            if (item.kind == ShopItemKind::PATTERN_TOME) {
                if (const auto* pat = findPattern(catalogs, item.catalogId)) {
                    PatternType pt = GameSession::patternTypeFromKey(pat->patternKey);
                    int curLv = session.evalContext().patterns[static_cast<size_t>(pt)].level;
                    hoverTip.subtitle = TextFormat("PATTERN TOME  |  Cost: $%d  |  Lv.%d -> Lv.%d",
                                                   item.cost, curLv, curLv + 1);
                }
            }
            hoverTip.accent = kindCol;
        }

        if (item.purchased) {
            ui::drawTextCentered("SOLD OUT", cx, static_cast<int>(card.y + 236), 18, GRAY);
        } else if (pickMode_ == DeckPickMode::NONE) {
            bool canAfford = (session.gold() >= item.cost);
            if (ui::drawButton({card.x + 22, card.y + 224, 190, 44},
                               TextFormat("Buy ($%d)", item.cost),
                               {45, 90, 140, 255}, {65, 120, 185, 255}, 18, canAfford)) {
                std::string err;
                Vector2 fxPos{cx, card.y + card.height * 0.5f};

                if (item.kind == ShopItemKind::CHARM) {
                    int slotIdx = session.firstFreeCharmSlot();
                    int newRcId = 0;
                    if (db.buyCharm(session.runId(), session.currentRound(), item.catalogId,
                                    item.cost, slotIdx, newRcId, err)) {
                        if (const auto* ch = findCharm(catalogs, item.catalogId)) {
                            session.onCharmBought(newRcId, *ch, slotIdx, item.cost);
                        }
                        item.purchased = true;
                        if (sfx) sfx->playCombo(2);
                        if (vfx) vfx->spawn("magic_circle", fxPos, 1.3f, GOLD);
                        statusBanner_ = TextFormat("Equipped %s into Charm Slot %d!",
                                                   item.title.c_str(), slotIdx + 1);
                        statusIsError_ = false;
                    } else {
                        statusBanner_ = err;
                        statusIsError_ = true;
                    }
                } else if (item.kind == ShopItemKind::PATTERN_TOME) {
                    if (db.buyPatternTome(session.runId(), session.currentRound(),
                                          item.catalogId, item.cost, err)) {
                        if (const auto* pat = findPattern(catalogs, item.catalogId)) {
                            session.onPatternTomeBought(*pat, item.cost);
                        }
                        item.purchased = true;
                        if (sfx) sfx->playCombo(3);
                        if (vfx) vfx->spawn("mana_burst", fxPos, 1.3f, LIME);
                        statusBanner_ = "Upgraded " + item.title + "!";
                        statusIsError_ = false;
                    } else {
                        statusBanner_ = err;
                        statusIsError_ = true;
                    }
                } else if (item.kind == ShopItemKind::BURN_SCROLL &&
                           session.evalContext().activeDeckSize <= 9) {
                    statusBanner_ = "Cannot burn below 9 cards!";
                    statusIsError_ = true;
                } else {
                    pendingOfferingIndex_ = i;
                    justOpenedPicker = true;
                    if (item.kind == ShopItemKind::STAMP) pickMode_ = DeckPickMode::STAMP;
                    else if (item.kind == ShopItemKind::BURN_SCROLL) pickMode_ = DeckPickMode::BURN;
                    else pickMode_ = DeckPickMode::MIRROR;
                }
            }
        }
    }

    // Reroll Button
    int rerollCost = 3 + rerollCount_;
    if (pickMode_ == DeckPickMode::NONE &&
        ui::drawButton({30, 592, 240, 48}, TextFormat("Reroll Shop ($%d)", rerollCost),
                       {95, 65, 130, 255}, {125, 85, 170, 255}, 19, session.gold() >= rerollCost)) {
        std::string err;
        if (db.rerollShop(session.runId(), session.currentRound(), rerollCost, err)) {
            session.onShopRerolled(rerollCost);
            ++rerollCount_;
            offerings_ = session.generateShopOfferings(catalogs, rerollCount_);
            if (sfx) sfx->playPickup();
            statusBanner_ = "Shop rerolled!";
            statusIsError_ = false;
        } else {
            statusBanner_ = err;
            statusIsError_ = true;
        }
    }

    // Status Banner
    ui::drawAlchemyPanel({290, 592, 960, 48},
                         statusIsError_ ? RED : Color{75, 120, 115, 255},
                         statusIsError_ ? Color{55, 18, 22, 240} : Color{16, 26, 32, 240});
    ui::drawTextCentered(statusBanner_.c_str(), 290.0f + 480.0f, 608, 17, statusIsError_ ? RED : GREEN);

    if (vfx) vfx->draw();

    // Deck Picker Modal
    if (pickMode_ != DeckPickMode::NONE && pendingOfferingIndex_ >= 0) {
        ui::drawFullScreenDim(0.80f);
        ui::drawAlchemyPanel({60, 40, 1160, 720}, GOLD, {16, 22, 32, 250});

        const auto& item = offerings_[pendingOfferingIndex_];
        const char* prompt = (pickMode_ == DeckPickMode::STAMP)
            ? TextFormat("SELECT A CARD TO APPLY %s ($%d)", item.title.c_str(), item.cost)
            : (pickMode_ == DeckPickMode::BURN
                ? TextFormat("SELECT A CARD TO BURN FOREVER ($%d)", item.cost)
                : TextFormat("SELECT A CARD TO MIRROR ($%d)", item.cost));
        ui::drawTextCentered(prompt, 640.0f, 64, 24, GOLD);

        if (!justOpenedPicker &&
            ui::drawButton({1055, 56, 140, 40}, "Cancel", {110, 45, 45, 255}, {145, 60, 60, 255}, 18)) {
            pickMode_ = DeckPickMode::NONE;
            pendingOfferingIndex_ = -1;
            return ShopResult::STAY;
        }

        auto cards = session.activeDeckCards();
        const int cols = 13;
        const float cW = 72.0f;
        const float cH = cW / atlas.aspectRatio();
        const float gapX = 12.0f;
        const float gapY = 18.0f;

        for (size_t idx = 0; idx < cards.size(); ++idx) {
            int col = static_cast<int>(idx % cols);
            int row = static_cast<int>(idx / cols);
            Rectangle r{92.0f + col * (cW + gapX), 124.0f + row * (cH + gapY), cW, cH};
            if (r.y + r.height > 735) break;

            bool hov = CheckCollisionPointRec(mouse, r);
            Vector2 center{r.x + r.width * 0.5f, r.y + r.height * 0.5f};
            atlas.drawCard3D(cards[idx].base.suit, cards[idx].base.rankOrder, center,
                             r.width * (hov ? 1.08f : 1.0f), r.height * (hov ? 1.08f : 1.0f),
                             0.0f, hov ? ((mouse.x - center.x) / (r.width * 0.5f)) : 0.0f,
                             hov ? 10.0f : 4.0f, WHITE, fourColorMode, hov,
                             cards[idx].stamp != StampType::NONE ? ui::stampShortLabel(cards[idx].stamp) : nullptr,
                             ui::stampBadgeColor(cards[idx].stamp));

            if (hov) {
                DrawRectangleRoundedLinesEx(r, 0.08f, 4, 3.0f, GOLD);
                if (!justOpenedPicker && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
                    std::string err;
                    bool ok = false;
                    if (pickMode_ == DeckPickMode::STAMP) {
                        ok = db.applyStamp(session.runId(), session.currentRound(),
                                           cards[idx].runCardId, item.catalogId, item.cost, err);
                        if (ok) {
                            if (const auto* st = findStamp(catalogs, item.catalogId)) {
                                session.onStampApplied(cards[idx].runCardId, *st, item.cost);
                            }
                            if (sfx) sfx->playCombo(1);
                            if (vfx) vfx->spawn("mana_burst", {640, 400}, 1.6f, SKYBLUE);
                            statusBanner_ = "Applied " + item.title + "!";
                        }
                    } else if (pickMode_ == DeckPickMode::BURN) {
                        ok = db.burnCard(session.runId(), session.currentRound(),
                                         cards[idx].runCardId, item.cost, err);
                        if (ok) {
                            session.onCardBurned(cards[idx].runCardId, item.cost);
                            if (sfx) sfx->playPlace();
                            if (vfx) vfx->spawn("blink_in", {640, 400}, 1.8f, RED);
                            statusBanner_ = "Burned card from deck!";
                        }
                    } else if (pickMode_ == DeckPickMode::MIRROR) {
                        int newId = 0;
                        ok = db.mirrorCard(session.runId(), session.currentRound(),
                                           cards[idx].runCardId, item.cost, newId, err);
                        if (ok) {
                            session.onCardMirrored(cards[idx].runCardId, newId, item.cost);
                            if (sfx) sfx->playCombo(4);
                            if (vfx) vfx->spawn("spawn_portal", {640, 400}, 1.8f, MAGENTA);
                            statusBanner_ = "Mirrored card into deck!";
                        }
                    }
                    if (ok) {
                        offerings_[pendingOfferingIndex_].purchased = true;
                        statusIsError_ = false;
                    } else {
                        statusBanner_ = err;
                        statusIsError_ = true;
                    }
                    pickMode_ = DeckPickMode::NONE;
                    pendingOfferingIndex_ = -1;
                }
            }
        }
    }

    if (pickMode_ == DeckPickMode::NONE) {
        ui::drawCursorTooltip(hoverTip);
    }

    return ShopResult::STAY;
}

} // namespace ga