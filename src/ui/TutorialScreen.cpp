#include "ui/TutorialScreen.hpp"
#include "ui/UiHelpers.hpp"
#include <algorithm>
#include <cmath>

namespace ga {

TutorialScreen::~TutorialScreen() {
    if (azrahLoaded_) {
        UnloadTexture(azrahTex_);
        azrahLoaded_ = false;
    }
}

void TutorialScreen::loadPortrait(const std::string& path) {
    if (azrahLoaded_) {
        UnloadTexture(azrahTex_);
        azrahLoaded_ = false;
    }
    if (FileExists(path.c_str())) {
        azrahTex_ = LoadTexture(path.c_str());
        if (azrahTex_.id != 0) {
            SetTextureFilter(azrahTex_, TEXTURE_FILTER_BILINEAR);
            azrahLoaded_ = true;
        }
    }
}

CardInstance TutorialScreen::makeCard(const CatalogBundle& catalogs, Suit suit,
                                      int rankOrder, StampType stamp) const {
    CardInstance inst;
    inst.stamp = stamp;
    for (const auto& c : catalogs.cards) {
        if (c.suit == suit && c.rankOrder == rankOrder) {
            inst.base = c;
            inst.runCardId = c.cardId;
            return inst;
        }
    }
    inst.base.suit = suit;
    inst.base.rankOrder = rankOrder;
    inst.base.pointValue = (rankOrder >= 10) ? 10 : rankOrder;
    return inst;
}

void TutorialScreen::start(const CatalogBundle& catalogs) {
    catalogs_ = catalogs;
    enterStep(Step::INTRO);
}

void TutorialScreen::enterStep(Step s) {
    step_ = s;
    textTimer_ = 0.0f;
    revealedChars_ = 0;
    selectedHandIdx_ = -1;
    draggingHandIdx_ = -1;
    discardMarked_.clear();
    actionCompleted_ = false;
    cascading_ = false;
    cascadeLine_ = 0;
    cascadeTimer_ = 0.0f;

    switch (step_) {
        case Step::INTRO:
            grid_.fill(std::nullopt);
            hand_.clear();
            dialogue_ = "Greetings, Apprentice! I am Azrah, Keeper of the Transmutation Grid. "
                        "Before you wager Gold in the vault, let us forge your first combos together.";
            actionCompleted_ = true;
            break;

        case Step::GRID_AND_VALUES:
            grid_.fill(std::nullopt);
            grid_[0] = makeCard(catalogs_, Suit::SPADES, 1);   // A = 1
            grid_[4] = makeCard(catalogs_, Suit::HEARTS, 7);   // 7 = 7
            grid_[8] = makeCard(catalogs_, Suit::CLUBS, 13);   // K = 10
            hand_.clear();
            dialogue_ = "You play a 52-card deck onto a 3x3 Grid. Aces = 1 pt, 2-10 = Face Value, "
                        "and J/Q/K = 10 pts. 8 Lines score: 3 Rows, 3 Columns, and 2 Diagonals. "
                        "Corners belong to 3 lines, and the Center belongs to 4 lines!";
            actionCompleted_ = true;
            break;

        case Step::TASK_PLACE_CORNER:
            grid_.fill(std::nullopt);
            grid_[0] = makeCard(catalogs_, Suit::HEARTS, 4);
            grid_[1] = makeCard(catalogs_, Suit::HEARTS, 5);
            hand_ = {
                makeCard(catalogs_, Suit::HEARTS, 6),
                makeCard(catalogs_, Suit::DIAMONDS, 9),
                makeCard(catalogs_, Suit::CLUBS, 2)
            };
            dialogue_ = "Your turn! Drag (or click) the 6 of Hearts into the glowing "
                        "Top-Right Corner slot to complete Row 1!";
            break;

        case Step::PATTERN_STACKING:
            dialogue_ = "Brilliant! Patterns on the SAME line STACK together! "
                        "4-5-6 of Hearts triggered Color Wave (+20,+1), Alchemy 15 (sum=15, +35,+2), "
                        "Flush (+40,+2), AND Ordered Run (+50,+6) = 1,920 pts from ONE line!";
            actionCompleted_ = true;
            break;

        case Step::TASK_DISCARD:
            hand_ = {
                makeCard(catalogs_, Suit::SPADES, 2),
                makeCard(catalogs_, Suit::CLUBS, 8),
                makeCard(catalogs_, Suit::HEARTS, 11)
            };
            dialogue_ = "Bad hand? You get 2 Discards per round (up to 3 cards each). "
                        "Right-click a card to mark it, then press Discard! Unused discards also pay +$1.";
            break;

        case Step::TASK_FINISH_CASCADE:
            grid_[0] = makeCard(catalogs_, Suit::HEARTS, 4);
            grid_[1] = makeCard(catalogs_, Suit::HEARTS, 5);
            grid_[2] = makeCard(catalogs_, Suit::HEARTS, 6);
            grid_[3] = makeCard(catalogs_, Suit::DIAMONDS, 9);
            grid_[4] = makeCard(catalogs_, Suit::SPADES, 5);
            grid_[5] = makeCard(catalogs_, Suit::SPADES, 6);
            grid_[6] = makeCard(catalogs_, Suit::CLUBS, 4);
            grid_[7] = makeCard(catalogs_, Suit::DIAMONDS, 2);
            grid_[8] = std::nullopt;
            hand_ = {
                makeCard(catalogs_, Suit::DIAMONDS, 6),
                makeCard(catalogs_, Suit::CLUBS, 10)
            };
            dialogue_ = "Almost full! Place the 6 of Diamonds in the Bottom-Right Corner "
                        "to trigger Trips in Col 3 and watch the 8-Line Score Cascade!";
            break;

        case Step::BOSSES_AND_ECONOMY:
            dialogue_ = "Clear 9 Rounds to beat the Final Boss (then push Endless Mode!). "
                        "Every 3rd round brings a Boss Curse like Blocked Center or No Diagonals. "
                        "Hold Gold for Interest: +$1 per $5 saved (up to +$5 per round)!";
            actionCompleted_ = true;
            break;

        case Step::SHOP_OVERVIEW:
            dialogue_ = "Between rounds, visit my Shop: equip up to 5 Passive Charms, apply Stamps "
                        "to cards, thin or clone cards with Burn/Mirror Scrolls, and level up patterns "
                        "with Tomes. Ready to begin your first real run, Apprentice?";
            actionCompleted_ = true;
            break;
    }

    lastEval_ = Evaluator::evaluateBoard(grid_, Evaluator::makeDefaultContext());
}

void TutorialScreen::drawAzrahPortrait(Rectangle frame, float bobY) const {
    Rectangle f = {frame.x, frame.y + bobY, frame.width, frame.height};
    DrawRectangleRounded({f.x + 4, f.y + 6, f.width, f.height}, 0.12f, 6, Fade(BLACK, 0.55f));
    DrawRectangleRounded(f, 0.12f, 6, {16, 22, 32, 255});

    if (azrahLoaded_) {
        Rectangle inner{f.x + 4, f.y + 4, f.width - 8, f.height - 8};
        DrawTexturePro(azrahTex_,
                       {0.0f, 0.0f, static_cast<float>(azrahTex_.width), static_cast<float>(azrahTex_.height)},
                       inner, {0.0f, 0.0f}, 0.0f, WHITE);
    } else {
        ui::drawTextCentered("AZRAH", f.x + f.width * 0.5f, static_cast<int>(f.y + f.height * 0.42f), 20, GOLD);
    }
    DrawRectangleRoundedLinesEx(f, 0.12f, 6, 2.5f, GOLD);
}

void TutorialScreen::drawTypewriterBody(int x, int y, int maxW, int fontSize, const std::string& text) const {
    std::string shown = text.substr(0, std::min<size_t>(revealedChars_, text.size()));
    std::string current;
    size_t start = 0;
    int lineY = y;
    while (start < shown.size()) {
        size_t sp = shown.find(' ', start);
        std::string word = (sp == std::string::npos) ? shown.substr(start) : shown.substr(start, sp - start);
        std::string cand = current.empty() ? word : (current + " " + word);
        if (!current.empty() && ui::measureText(cand.c_str(), fontSize) > maxW) {
            ui::drawText(current.c_str(), x, lineY, fontSize, RAYWHITE);
            lineY += fontSize + 7;
            current = word;
        } else {
            current = cand;
        }
        if (sp == std::string::npos) break;
        start = sp + 1;
    }
    if (!current.empty()) {
        ui::drawText(current.c_str(), x, lineY, fontSize, RAYWHITE);
    }
}

TutorialResult TutorialScreen::updateAndDraw(const CardAtlas& atlas, VfxManager& vfx,
                                             SoundEffects& sfx, bool fourColorMode) {
    float dt = GetFrameTime();
    float nowSec = static_cast<float>(GetTime());
    Vector2 mouse = ui::mousePos();

    // Advance typewriter
    textTimer_ += dt * 62.0f;
    int targetChars = static_cast<int>(textTimer_);
    if (targetChars > revealedChars_) {
        revealedChars_ = std::min(static_cast<int>(dialogue_.size()), targetChars);
    }
    if ((IsKeyPressed(KEY_SPACE) || IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) &&
        revealedChars_ < static_cast<int>(dialogue_.size())) {
        revealedChars_ = static_cast<int>(dialogue_.size());
    }

    // Top Bar
    ui::drawFullWidthTopBar(68.0f);
    ui::drawText("AZRAH'S ALCHEMY TUTORIAL", 26, 20, 26, GOLD);
    ui::drawText(TextFormat("STEP %d / 8", static_cast<int>(step_) + 1), 460, 24, 19, SKYBLUE);

    if (ui::drawButton({1055, 15, 200, 38}, "Skip Tutorial", {85, 44, 48, 255}, {120, 58, 64, 255}, 16)) {
        return TutorialResult::START_FIRST_RUN;
    }

    // Center-stage Steps (INTRO, BOSSES, SHOP) vs Interactive Board Steps
    bool boardMode = (step_ == Step::GRID_AND_VALUES ||
                      step_ == Step::TASK_PLACE_CORNER ||
                      step_ == Step::PATTERN_STACKING ||
                      step_ == Step::TASK_DISCARD ||
                      step_ == Step::TASK_FINISH_CASCADE);

    if (!boardMode) {
        ui::drawTransmutationSeal({640.0f, 200.0f}, 125.0f, nowSec, 0.22f);

        if (step_ == Step::SHOP_OVERVIEW) {
            // Visual showcase of Shop item medallions
            struct Badge { const char* title; const char* sub; Color col; };
            Badge badges[4] = {
                {"CHARMS", "Max 5 Passive Relics", GOLD},
                {"STAMPS", "Upgrade Card Suits/Chips", SKYBLUE},
                {"SCROLLS", "Burn or Mirror Cards", MAGENTA},
                {"TOMES", "Level Up Patterns", LIME}
            };
            for (int i = 0; i < 4; ++i) {
                Rectangle b{180.0f + i * 235.0f, 120.0f, 215.0f, 150.0f};
                ui::drawAlchemyPanel(b, badges[i].col);
                ui::drawTextCentered(badges[i].title, b.x + b.width * 0.5f, 155, 22, badges[i].col);
                ui::drawTextCentered(badges[i].sub, b.x + b.width * 0.5f, 198, 14, LIGHTGRAY);
            }
        } else if (step_ == Step::BOSSES_AND_ECONOMY) {
            ui::drawAlchemyPanel({250, 120, 780, 175}, RED);
            ui::drawTextCentered("BOSS CURSES (ROUNDS 3, 6, 9)", 640.0f, 146, 22, RED);
            ui::drawTextCentered("Broken Compass (No Diagonals)  |  Cursed Center (Slot 4 Blocked)", 640.0f, 188, 16, WHITE);
            ui::drawTextCentered("Royalty Ban (J/Q/K = 0)  |  Monochrome Curse  |  Heavy Tax (0 Discards)", 640.0f, 218, 15, LIGHTGRAY);
            ui::drawTextCentered("INTEREST: +$1 PER $5 HELD (MAX +$5)", 640.0f, 254, 17, YELLOW);
        }

        // Large Azrah Portrait + Dialogue Box
        ui::drawAlchemyPanel({120, 355, 1040, 285}, GOLD);
        drawAzrahPortrait({150, 385, 220, 220}, std::sin(nowSec * 2.2f) * 4.0f);
        ui::drawText("AZRAH - MASTER ALCHEMIST", 405, 385, 22, GOLD);
        DrawLine(405, 418, 1120, 418, Fade(GOLD, 0.35f));
        drawTypewriterBody(405, 436, 700, 20, dialogue_);

        if (step_ == Step::SHOP_OVERVIEW) {
            if (ui::drawButton({490, 675, 300, 56}, "Begin My First Run ->",
                               {38, 115, 68, 255}, {52, 152, 88, 255}, 21)) {
                return TutorialResult::START_FIRST_RUN;
            }
        } else {
            if (ui::drawButton({530, 675, 220, 52}, "Continue ->",
                               {45, 90, 140, 255}, {65, 120, 185, 255}, 20)) {
                if (step_ == Step::INTRO) enterStep(Step::GRID_AND_VALUES);
                else if (step_ == Step::BOSSES_AND_ECONOMY) enterStep(Step::SHOP_OVERVIEW);
            }
        }
    } else {
        // Interactive Board Mode: Grid + Hand on Left, Azrah + Dialogue on Right!
        const float cardH = 118.0f;
        const float cardW = cardH * atlas.aspectRatio();
        const float gridGap = 15.0f;
        const float gridStartX = 400.0f - (cardW * 3 + gridGap * 2) * 0.5f;
        const float gridStartY = 128.0f;

        auto slotRect = [&](int pos) -> Rectangle {
            return {gridStartX + (pos % 3) * (cardW + gridGap),
                    gridStartY + (pos / 3) * (cardH + gridGap), cardW, cardH};
        };
        auto slotCenter = [&](int pos) -> Vector2 {
            Rectangle r = slotRect(pos);
            return {r.x + r.width * 0.5f, r.y + r.height * 0.5f};
        };

        float handGap = 16.0f;
        float handTotalW = hand_.size() * cardW + (hand_.empty() ? 0.0f : (hand_.size() - 1) * handGap);
        float handStartX = 400.0f - handTotalW * 0.5f;
        float handY = 580.0f;
        auto handRect = [&](int idx) -> Rectangle {
            float yOff = (idx == selectedHandIdx_) ? -18.0f : (discardMarked_.count(idx) ? -12.0f : 0.0f);
            return {handStartX + idx * (cardW + handGap), handY + yOff, cardW, cardH};
        };

        int hoveredSlot = -1;
        for (int i = 0; i < 9; ++i) {
            if (CheckCollisionPointRec(mouse, slotRect(i))) { hoveredSlot = i; break; }
        }

        // Determine target slot/card for current guided step
        int requiredSlot = -1;
        int requiredHandIdx = -1;
        if (step_ == Step::TASK_PLACE_CORNER && !actionCompleted_) {
            requiredSlot = 2;
            requiredHandIdx = 0; // 6 of Hearts
        } else if (step_ == Step::TASK_FINISH_CASCADE && !actionCompleted_) {
            requiredSlot = 8;
            requiredHandIdx = 0; // 6 of Diamonds
        }

        // Handle input on interactive steps
        if (requiredSlot >= 0) {
            auto tryTutorialPlace = [&](int hIdx, int sIdx) {
                if (hIdx == requiredHandIdx && sIdx == requiredSlot && !grid_[sIdx].has_value()) {
                    grid_[sIdx] = hand_[hIdx];
                    hand_.erase(hand_.begin() + hIdx);
                    selectedHandIdx_ = -1;
                    draggingHandIdx_ = -1;
                    actionCompleted_ = true;
                    sfx.playPlace();
                    vfx.spawn("blink_in", slotCenter(sIdx), 1.45f, GOLD);
                    vfx.spawn("magic_circle", slotCenter(sIdx), 1.55f, WHITE);
                    vfx.addShake(5.0f);

                    lastEval_ = Evaluator::evaluateBoard(grid_, Evaluator::makeDefaultContext());
                    if (step_ == Step::TASK_PLACE_CORNER) {
                        sfx.playCombo(3);
                        enterStep(Step::PATTERN_STACKING);
                    } else if (step_ == Step::TASK_FINISH_CASCADE) {
                        cascading_ = true;
                        cascadeLine_ = 0;
                        cascadeTimer_ = 0.0f;
                        sfx.playCombo(1);
                    }
                }
            };

            if (draggingHandIdx_ < 0) {
                for (int i = 0; i < static_cast<int>(hand_.size()); ++i) {
                    if (CheckCollisionPointRec(mouse, handRect(i)) && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
                        draggingHandIdx_ = i;
                        dragStart_ = mouse;
                        dragMoved_ = false;
                        sfx.playPickup();
                    }
                }
                if (IsMouseButtonPressed(MOUSE_LEFT_BUTTON) && selectedHandIdx_ >= 0 && hoveredSlot >= 0) {
                    tryTutorialPlace(selectedHandIdx_, hoveredSlot);
                }
            } else {
                if (std::hypot(mouse.x - dragStart_.x, mouse.y - dragStart_.y) > 8.0f) dragMoved_ = true;
                if (IsMouseButtonReleased(MOUSE_LEFT_BUTTON)) {
                    if (hoveredSlot >= 0) tryTutorialPlace(draggingHandIdx_, hoveredSlot);
                    if (draggingHandIdx_ >= 0) {
                        if (!dragMoved_) selectedHandIdx_ = (selectedHandIdx_ == draggingHandIdx_) ? -1 : draggingHandIdx_;
                        draggingHandIdx_ = -1;
                    }
                }
            }
        } else if (step_ == Step::TASK_DISCARD && !actionCompleted_) {
            for (int i = 0; i < static_cast<int>(hand_.size()); ++i) {
                if (CheckCollisionPointRec(mouse, handRect(i)) && IsMouseButtonPressed(MOUSE_RIGHT_BUTTON)) {
                    if (discardMarked_.count(i)) discardMarked_.erase(i);
                    else discardMarked_.insert(i);
                }
            }
        }

        // Step 5 Cascade animation
        if (cascading_) {
            cascadeTimer_ += dt;
            if (cascadeTimer_ >= 0.45f) {
                cascadeTimer_ = 0.0f;
                ++cascadeLine_;
                if (cascadeLine_ >= 8) {
                    cascading_ = false;
                    vfx.spawn("confetti", slotCenter(4), 2.1f, WHITE);
                    sfx.playWin();
                    dialogue_ = TextFormat("Cascade complete! Total Board Score: %lld pts! "
                                           "Now let's cover Bosses and the Shop.",
                                           static_cast<long long>(lastEval_.totalScore));
                    revealedChars_ = static_cast<int>(dialogue_.size());
                } else {
                    const auto& ln = lastEval_.lines[cascadeLine_];
                    if (!ln.triggeredPatterns.empty()) {
                        vfx.spawn("mana_burst", slotCenter(ln.slots[1]), 1.3f, GOLD);
                        vfx.spawnFloatingText(TextFormat("+%lld", static_cast<long long>(ln.finalScore)),
                                              slotCenter(ln.slots[1]), GOLD, 24);
                        sfx.playCombo(cascadeLine_ % 6);
                    }
                }
            }
        }

        // Draw Board & Highlights
        ui::drawTransmutationSeal(slotCenter(4), 210.0f, nowSec, 0.10f);

        for (int i = 0; i < 9; ++i) {
            Rectangle r = slotRect(i);
            Vector2 c = slotCenter(i);
            bool isHighlight = false;
            Color hlCol = GOLD;

            if (step_ == Step::GRID_AND_VALUES) {
                if (i == 0 || i == 2 || i == 6 || i == 8) { isHighlight = true; hlCol = SKYBLUE; }
                if (i == 4) { isHighlight = true; hlCol = GOLD; }
            } else if (i == requiredSlot) {
                isHighlight = true;
                hlCol = GOLD;
            }

            if (grid_[i].has_value()) {
                atlas.drawCard3D(grid_[i]->base.suit, grid_[i]->base.rankOrder, c, cardW, cardH,
                                 0.0f, 0.0f, 5.0f, WHITE, fourColorMode, false);
            } else {
                DrawRectangleRounded(r, 0.08f, 6, isHighlight ? Color{36, 56, 62, 255} : Color{20, 30, 36, 225});
                float pulse = isHighlight ? (2.5f + std::sin(nowSec * 6.0f) * 1.2f) : 1.5f;
                DrawRectangleRoundedLinesEx(r, 0.08f, 6, pulse, isHighlight ? hlCol : Color{58, 78, 86, 255});
                const char* multHint = (i == 4) ? "4X" : ((i == 0 || i == 2 || i == 6 || i == 8) ? "3X" : "2X");
                ui::drawTextCentered(multHint, c.x, static_cast<int>(c.y - 9), 18,
                                     isHighlight ? hlCol : Color{78, 108, 116, 255});
                if (i == requiredSlot) {
                    ui::drawTextCentered("DROP HERE", c.x, static_cast<int>(r.y + r.height + 4), 13, GOLD);
                }
            }
        }

        if (cascading_ && cascadeLine_ < 8) {
            for (int pos : Evaluator::LINES[cascadeLine_]) {
                DrawRectangleRoundedLinesEx(slotRect(pos), 0.08f, 6, 4.0f, GOLD);
            }
        }

        // Draw Hand
        for (int pass = 0; pass < 2; ++pass) {
            for (int i = 0; i < static_cast<int>(hand_.size()); ++i) {
                bool isDrag = (i == draggingHandIdx_);
                if ((pass == 0 && isDrag) || (pass == 1 && !isDrag)) continue;
                Rectangle r = handRect(i);
                Vector2 c = isDrag ? mouse : Vector2{r.x + r.width * 0.5f, r.y + r.height * 0.5f};
                atlas.drawCard3D(hand_[i].base.suit, hand_[i].base.rankOrder, c,
                                 cardW * (isDrag ? 1.12f : 1.0f), cardH * (isDrag ? 1.12f : 1.0f),
                                 0.0f, 0.0f, isDrag ? 16.0f : 6.0f, WHITE, fourColorMode,
                                 i == requiredHandIdx || i == selectedHandIdx_);
                if (i == requiredHandIdx) {
                    DrawRectangleRoundedLinesEx(r, 0.08f, 6, 3.0f, GOLD);
                } else if (discardMarked_.count(i)) {
                    DrawRectangleRoundedLinesEx(r, 0.08f, 6, 3.0f, RED);
                    ui::drawTextCentered("DISCARD", c.x, static_cast<int>(r.y - 18), 13, RED);
                }
            }
        }

        if (step_ == Step::TASK_DISCARD && !actionCompleted_) {
            if (ui::drawButton({605, 618, 175, 46},
                               TextFormat("Discard (%d)", static_cast<int>(discardMarked_.size())),
                               MAROON, RED, 18, !discardMarked_.empty())) {
                for (int idx : discardMarked_) {
                    if (idx >= 0 && idx < static_cast<int>(hand_.size())) {
                        vfx.spawn("blink_in", {handRect(idx).x + cardW * 0.5f, handY + cardH * 0.5f}, 1.3f, RED);
                        hand_[idx] = makeCard(catalogs_, Suit::DIAMONDS, 6);
                    }
                }
                discardMarked_.clear();
                actionCompleted_ = true;
                sfx.playPlace();
                dialogue_ = "Nice! You tossed the unwanted cards and drew fresh replacements!";
                revealedChars_ = static_cast<int>(dialogue_.size());
            }
        }

        // Right Panel: Azrah Dialogue + Live Pattern Breakdown
        ui::drawAlchemyPanel({785, 100, 470, 560}, GOLD);
        drawAzrahPortrait({808, 122, 118, 118}, std::sin(nowSec * 2.2f) * 3.0f);
        ui::drawText("AZRAH", 944, 126, 24, GOLD);
        ui::drawText("MASTER ALCHEMIST", 944, 156, 14, SKYBLUE);
        ui::drawText(TextFormat("Board Score: %lld", static_cast<long long>(lastEval_.totalScore)),
                     944, 192, 19, YELLOW);

        DrawLine(808, 254, 1230, 254, Fade(GOLD, 0.3f));
        drawTypewriterBody(810, 272, 422, 18, dialogue_);

        // Show Next button once interactive requirement is done
        if (actionCompleted_ && !cascading_) {
            if (ui::drawButton({905, 588, 230, 50}, "Next Lesson ->",
                               {38, 110, 68, 255}, {52, 145, 88, 255}, 19)) {
                if (step_ == Step::GRID_AND_VALUES) enterStep(Step::TASK_PLACE_CORNER);
                else if (step_ == Step::PATTERN_STACKING) enterStep(Step::TASK_DISCARD);
                else if (step_ == Step::TASK_DISCARD) enterStep(Step::TASK_FINISH_CASCADE);
                else if (step_ == Step::TASK_FINISH_CASCADE) enterStep(Step::BOSSES_AND_ECONOMY);
            }
        }
    }

    vfx.draw();
    return TutorialResult::STAY;
}

} // namespace ga