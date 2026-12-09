#include "core/Evaluator.hpp"
#include "core/GameSession.hpp"
#include "db/DatabaseManager.hpp"
#include "ui/CardAtlas.hpp"
#include "ui/LeaderboardScreen.hpp"
#include "ui/ShopScreen.hpp"
#include "ui/SoundEffects.hpp"
#include "ui/TutorialScreen.hpp"
#include "ui/UiHelpers.hpp"
#include "ui/VfxManager.hpp"
#include "raylib.h"
#include <algorithm>
#include <cmath>
#include <ctime>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

enum class AppState {
    LOGIN,
    MENU,
    TUTORIAL,
    BOARD,
    RESOLVING,
    ROUND_END,
    SHOP,
    DECK_VIEW,
    LEADERBOARD,
    ANALYTICS
};

struct HandCardAnim {
    Vector2 pos{420.0f, 700.0f};
    float scale = 1.0f;
    float rot = 0.0f;
    float tiltX = 0.0f;
    float shadow = 5.0f;
    float drawFlip = 1.0f;
    float drawDelay = 0.0f;
    bool sfxPlayed = true;
};

struct DiscardingCardAnim {
    ga::CardInstance card;
    Vector2 pos{};
    Vector2 vel{};
    float rot = 0.0f;
    float rotSpeed = 0.0f;
    float scale = 1.0f;
    float elapsed = 0.0f;
    float duration = 0.40f;
};

int main() {
    ga::DatabaseManager db;
    ga::DbConfig cfg;
    std::string dbErr;
    if (!db.connect(cfg, dbErr)) {
        TraceLog(LOG_ERROR, "DB Connect failed: %s", dbErr.c_str());
        return 1;
    }

    ga::CatalogBundle catalogs;
    catalogs.cards    = db.loadCardsCatalog(dbErr);
    catalogs.charms   = db.loadCharmsCatalog(dbErr);
    catalogs.stamps   = db.loadStampsCatalog(dbErr);
    catalogs.patterns = db.loadPatternsCatalog(dbErr);

    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_WINDOW_HIGHDPI);
    InitWindow(ga::ui::VIRTUAL_W, ga::ui::VIRTUAL_H, "Grid Alchemist");
    SetWindowMinSize(640, 400);
    SetTargetFPS(60);

    {
        int mon = GetCurrentMonitor();
        int monW = GetMonitorWidth(mon);
        int monH = GetMonitorHeight(mon);
        if (monW > 0 && monH > 0 && (monW < 1340 || monH < 860)) {
            float fit = std::min((monW - 80) / static_cast<float>(ga::ui::VIRTUAL_W),
                                 (monH - 100) / static_cast<float>(ga::ui::VIRTUAL_H));
            fit = std::max(0.55f, fit);
            SetWindowSize(static_cast<int>(ga::ui::VIRTUAL_W * fit),
                          static_cast<int>(ga::ui::VIRTUAL_H * fit));
        }
    }

    ga::ui::loadGameFont("assets/fonts/upheavtt.ttf", 48);
    ga::ui::updateViewport(GetScreenWidth(), GetScreenHeight());

    RenderTexture2D canvas = LoadRenderTexture(ga::ui::viewport().virtualW, ga::ui::viewport().virtualH);
    SetTextureFilter(canvas.texture, TEXTURE_FILTER_BILINEAR);

    ga::CardAtlas atlas;
    atlas.loadSpriteSheet("assets/cards/cards_sheet.png", 15, 6);

    ga::VfxManager vfx;
    vfx.loadAllFromDir("assets/vfx");

    ga::SoundEffects sfx;
    sfx.init();
    sfx.loadMusicFromDir("assets/sounds");

    ga::TutorialScreen tutorialScreen;
    tutorialScreen.loadPortrait("assets/icons/azzrah.png");

    ga::GameSession session;
    ga::ShopScreen shopScreen;
    ga::LeaderboardScreen lbScreen;

    AppState state = AppState::LOGIN;
    int playerId = 0;
    std::string username;
    std::string passwordInput;
    int activeInputField = 0;
    std::string authStatus;
    bool authIsError = false;
    int activeRunId = 0;

    int selectedHandIdx = -1;
    int draggingHandIdx = -1;
    Vector2 dragPressMouse{};
    bool dragMovedBeyondTap = false;
    Vector2 prevMousePos{};
    std::unordered_map<int, HandCardAnim> handAnimById;
    std::vector<DiscardingCardAnim> discardingCards;
    std::array<float, 9> slotPopScale{};
    slotPopScale.fill(1.0f);

    std::set<int> discardIndices;
    bool discardMarkMode = false;
    bool fourColorMode = false;
    ga::RoundResolutionSummary roundSummary{};
    int cascadeLine = 0;
    float cascadeTimer = 0.0f;
    int64_t animatedScore = 0;
    double displayedRollingScore = 0.0;
    std::string boardErrToast;

    const float cardH = 122.0f;
    const float cardW = cardH * atlas.aspectRatio();
    const float gridGap = 16.0f;
    const float gridTotalW = cardW * 3 + gridGap * 2;
    const float gridStartX = 435.0f - gridTotalW * 0.5f;
    const float gridStartY = 148.0f;
    const Rectangle deckRect{42.0f, 606.0f, cardW * 0.80f, cardH * 0.80f};
    const Vector2 deckCenter{deckRect.x + deckRect.width * 0.5f, deckRect.y + deckRect.height * 0.5f};

    auto slotRect = [&](int pos) -> Rectangle {
        return {
            gridStartX + (pos % 3) * (cardW + gridGap),
            gridStartY + (pos / 3) * (cardH + gridGap),
            cardW,
            cardH
        };
    };

    auto slotCenter = [&](int pos) -> Vector2 {
        Rectangle r = slotRect(pos);
        return {r.x + r.width * 0.5f, r.y + r.height * 0.5f};
    };

    auto syncHandDrawAnimations = [&](float baseDelay) {
        std::unordered_set<int> presentIds;
        int newDrawCount = 0;
        for (const auto& c : session.hand()) {
            presentIds.insert(c.runCardId);
            if (handAnimById.find(c.runCardId) == handAnimById.end()) {
                HandCardAnim anim;
                anim.pos = deckCenter;
                anim.scale = 0.78f;
                anim.rot = -18.0f;
                anim.shadow = 10.0f;
                anim.drawFlip = 0.0f;
                anim.drawDelay = baseDelay + newDrawCount * 0.065f;
                anim.sfxPlayed = false;
                handAnimById[c.runCardId] = anim;
                ++newDrawCount;
            }
        }
        for (auto it = handAnimById.begin(); it != handAnimById.end();) {
            if (!presentIds.count(it->first)) it = handAnimById.erase(it);
            else ++it;
        }
    };

    auto resetAndDealHandAnimations = [&]() {
        handAnimById.clear();
        discardingCards.clear();
        syncHandDrawAnimations(0.05f);
    };

    auto triggerBossIntroVfx = [&]() {
        if (session.evalContext().boss != ga::BossModifier::NONE) {
            Vector2 mid = slotCenter(4);
            vfx.spawn("spawn_portal", mid, 2.0f, WHITE);
            vfx.spawnFloatingText(ga::GameSession::bossName(session.evalContext().boss),
                                  {mid.x, mid.y - 60.0f}, RED, 20, 1.8f);
            vfx.addShake(4.0f);
        }
    };

    auto triggerLineVfx = [&](int lineIdx, int comboStep) {
        if (lineIdx < 0 || lineIdx >= 8) return;
        const auto& ln = roundSummary.eval.lines[lineIdx];
        if (ln.disabledByBoss || ln.finalScore <= 0) return;

        Vector2 mid = slotCenter(ln.slots[1]);
        vfx.spawnFloatingText(TextFormat("+%lld", static_cast<long long>(ln.finalScore)),
                              {mid.x, mid.y - 16.0f}, GOLD, 28, 1.25f);

        bool hasBig = false, hasAlchemy = false, hasOther = false;
        for (auto p : ln.triggeredPatterns) {
            if (p == ga::PatternType::ORDERED_RUN || p == ga::PatternType::TRIPS) hasBig = true;
            else if (p == ga::PatternType::ALCHEMY_15 || p == ga::PatternType::ALCHEMY_21) hasAlchemy = true;
            else hasOther = true;
        }

        if (hasBig) {
            vfx.spawn("magic_circle", mid, 1.55f, WHITE);
            vfx.addShake(6.5f);
            sfx.playCombo(comboStep + 2);
        } else if (hasAlchemy) {
            vfx.spawn("mana_burst", mid, 1.50f, WHITE);
            vfx.addShake(4.5f);
            sfx.playCombo(comboStep + 1);
        } else if (hasOther) {
            vfx.spawn("frost_nova", mid, 1.25f, SKYBLUE);
            vfx.addShake(2.5f);
            sfx.playCombo(comboStep);
        }
    };

    auto triggerRoundEndVfx = [&]() {
        if (roundSummary.cleared) {
            Vector2 mid = slotCenter(4);
            vfx.spawn("confetti", {mid.x, mid.y - 20.0f}, 2.2f, WHITE);
            vfx.spawn("coin_collect", {mid.x, mid.y + 45.0f}, 1.8f, WHITE);
            sfx.playWin();
        } else {
            vfx.spawn("spawn_portal", slotCenter(4), 1.9f, RED);
            vfx.addShake(7.0f);
        }
    };

    auto startRunWithSeed = [&](uint64_t seed) {
        int newRunId = 0;
        std::string err;
        if (db.createRun(playerId, seed, newRunId, err)) {
            ga::RunStateData rs;
            if (db.loadRunState(newRunId, rs, err)) {
                session.loadFromRunState(rs, catalogs);
                activeRunId = newRunId;
                selectedHandIdx = -1;
                draggingHandIdx = -1;
                discardIndices.clear();
                discardMarkMode = false;
                boardErrToast.clear();
                state = AppState::BOARD;
                resetAndDealHandAnimations();
                triggerBossIntroVfx();
            }
        } else {
            authStatus = err;
            authIsError = true;
        }
    };

    auto executeCardPlacement = [&](int handIdx, int targetSlot) {
        ga::StampType placedStamp = session.hand()[handIdx].stamp;
        if (!session.placeCard(handIdx, targetSlot)) return false;

        syncHandDrawAnimations(0.06f);
        slotPopScale[targetSlot] = 1.26f;
        Vector2 center = slotCenter(targetSlot);
        vfx.spawn("blink_in", center, 1.45f, GOLD);
        sfx.playPlace();

        if (placedStamp == ga::StampType::GOLD_STAMP) {
            vfx.spawn("coin_collect", center, 1.45f, WHITE);
            vfx.spawnFloatingText("+$3", {center.x, center.y - 24.0f}, YELLOW, 26, 1.1f);
            sfx.playCoin();
        }

        selectedHandIdx = -1;
        draggingHandIdx = -1;
        discardIndices.clear();
        discardMarkMode = false;

        if (session.isBoardFull()) {
            roundSummary = session.resolveRound();
            std::string newStatus = "ACTIVE";
            std::string newPhase = "SHOP";
            if (!roundSummary.cleared) {
                newStatus = "LOST";
                newPhase = "ROUND";
            } else if (session.currentRound() == 9) {
                newStatus = "WON";
            }

            std::string err;
            if (!db.recordCompletedBoard(
                    session.runId(), session.currentRound(),
                    ga::GameSession::bossKey(session.evalContext().boss),
                    roundSummary.eval.totalScore, roundSummary.eval.bestLineScore,
                    session.grid(), roundSummary.shatteredRunCardIds,
                    session.alchemistLedgerBonus(), session.totalRunScore(),
                    session.gold(), newStatus, newPhase, err)) {
                TraceLog(LOG_ERROR, "recordCompletedBoard failed: %s", err.c_str());
                boardErrToast = "Save Error: " + err;
            } else {
                boardErrToast.clear();
            }

            activeRunId = db.findActiveRunId(playerId, err);
            state = AppState::RESOLVING;
            cascadeLine = 0;
            cascadeTimer = 0.0f;
            animatedScore = roundSummary.eval.lines[0].finalScore;
            displayedRollingScore = 0.0;
            triggerLineVfx(0, 0);
        }
        return true;
    };

    while (!WindowShouldClose()) {
        float dt = GetFrameTime();
        float nowSec = static_cast<float>(GetTime());
        if (IsKeyPressed(KEY_F11)) ToggleBorderlessWindowed();
        if (IsKeyPressed(KEY_M) && state != AppState::LOGIN) sfx.setMuted(!sfx.isMuted());

        ga::ui::updateViewport(GetScreenWidth(), GetScreenHeight());
        const auto& vp = ga::ui::viewport();
        if (canvas.texture.width != vp.virtualW || canvas.texture.height != vp.virtualH) {
            UnloadRenderTexture(canvas);
            canvas = LoadRenderTexture(vp.virtualW, vp.virtualH);
            SetTextureFilter(canvas.texture, TEXTURE_FILTER_BILINEAR);
        }

        vfx.update(dt);

        ga::MusicTrack desiredMusic = ga::MusicTrack::MENU;
        if (state == AppState::SHOP) {
            desiredMusic = ga::MusicTrack::SHOP;
        } else if (state == AppState::ROUND_END) {
            desiredMusic = roundSummary.cleared ? ga::MusicTrack::WIN : ga::MusicTrack::LOSE;
        } else if (state == AppState::BOARD || state == AppState::RESOLVING || state == AppState::DECK_VIEW) {
            desiredMusic = (session.evalContext().boss != ga::BossModifier::NONE)
                ? ga::MusicTrack::BOSS
                : ga::MusicTrack::BATTLE;
        }
        sfx.updateMusic(desiredMusic, dt);

        Vector2 mouse = ga::ui::mousePos();
        Vector2 mouseDelta{mouse.x - prevMousePos.x, mouse.y - prevMousePos.y};
        prevMousePos = mouse;

        BeginTextureMode(canvas);

        ga::ui::drawAlchemyBackdrop(nowSec);

        Camera2D uiCam{};
        uiCam.offset = {vp.padX, vp.padY};
        uiCam.zoom = 1.0f;
        BeginMode2D(uiCam);

        // ------------------------------------------------------------
        // 1. ALCHEMY LOGIN SCREEN
        // ------------------------------------------------------------
        if (state == AppState::LOGIN) {
            if (IsKeyPressed(KEY_TAB)) activeInputField = 1 - activeInputField;
            if (activeInputField == 0) ga::ui::handleTextInput(username, 24);
            else ga::ui::handleTextInput(passwordInput, 32);

            ga::ui::drawTransmutationSeal({640.0f, 125.0f}, 98.0f, nowSec, 0.22f);
            ga::ui::drawTextCentered("GRID ALCHEMIST", 640.0f, 88, 52, GOLD);
            ga::ui::drawTextCentered("ARCANE 3x3 SPATIAL DECKBUILDER", 640.0f, 150, 19, SKYBLUE);

            ga::ui::drawAlchemyPanel({380, 215, 520, 385}, GOLD);
            ga::ui::drawTextCentered("ENTER THE LABORATORY", 640.0f, 240, 22, GOLD);

            Rectangle userBox{430, 305, 420, 46};
            Rectangle passBox{430, 395, 420, 46};
            if (IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
                if (CheckCollisionPointRec(mouse, userBox)) activeInputField = 0;
                else if (CheckCollisionPointRec(mouse, passBox)) activeInputField = 1;
            }

            ga::ui::drawText("ALCHEMIST NAME:", 430, 280, 16, LIGHTGRAY);
            DrawRectangleRounded(userBox, 0.16f, 4, {12, 16, 24, 255});
            DrawRectangleRoundedLinesEx(userBox, 0.16f, 4, 2.0f, activeInputField == 0 ? GOLD : Color{70, 82, 105, 255});
            ga::ui::drawText(username.c_str(), 446, 318, 20, WHITE);

            ga::ui::drawText("SECRET PHRASE:", 430, 370, 16, LIGHTGRAY);
            DrawRectangleRounded(passBox, 0.16f, 4, {12, 16, 24, 255});
            DrawRectangleRoundedLinesEx(passBox, 0.16f, 4, 2.0f, activeInputField == 1 ? GOLD : Color{70, 82, 105, 255});
            std::string masked(passwordInput.size(), '*');
            ga::ui::drawText(masked.c_str(), 446, 408, 20, WHITE);

            bool doLogin = ga::ui::drawButton({430, 472, 200, 48}, "Login",
                                              {38, 108, 66, 255}, {52, 144, 88, 255}, 20);
            bool doReg   = ga::ui::drawButton({650, 472, 200, 48}, "Register",
                                              {48, 82, 138, 255}, {68, 114, 184, 255}, 20);
            if (IsKeyPressed(KEY_ENTER)) doLogin = true;

            if (doLogin) {
                std::string err;
                if (db.loginPlayer(username, passwordInput, playerId, err)) {
                    activeRunId = db.findActiveRunId(playerId, err);
                    authStatus.clear();
                    if (!db.playerHasAnyRun(playerId, err)) {
                        tutorialScreen.start(catalogs);
                        state = AppState::TUTORIAL;
                    } else {
                        state = AppState::MENU;
                    }
                } else {
                    authStatus = err;
                    authIsError = true;
                }
            } else if (doReg) {
                std::string err;
                if (db.registerPlayer(username, passwordInput, playerId, err)) {
                    activeRunId = 0;
                    authStatus = "Account created!";
                    authIsError = false;
                    tutorialScreen.start(catalogs);
                    state = AppState::TUTORIAL;
                } else {
                    authStatus = err;
                    authIsError = true;
                }
            }

            if (!authStatus.empty()) {
                ga::ui::drawTextCentered(authStatus.c_str(), 640.0f, 545, 17, authIsError ? RED : GREEN);
            }
            ga::ui::drawTextCentered("TAB: SWITCH FIELD   |   ENTER: LOGIN   |   F11: FULLSCREEN",
                                     640.0f, 755, 16, GRAY);
        }
        // ------------------------------------------------------------
        // 2. ALCHEMY MAIN MENU
        // ------------------------------------------------------------
        else if (state == AppState::MENU) {
            ga::ui::drawTransmutationSeal({640.0f, 118.0f}, 102.0f, nowSec, 0.24f);
            ga::ui::drawTextCentered("GRID ALCHEMIST", 640.0f, 76, 52, GOLD);
            ga::ui::drawTextCentered(TextFormat("ALCHEMIST: %s", username.c_str()), 640.0f, 142, 20, SKYBLUE);

            float bobL = std::sin(nowSec * 1.8f) * 10.0f;
            float bobR = std::sin(nowSec * 1.8f + 1.5f) * 10.0f;
            atlas.drawCard3D(ga::Suit::HEARTS, 1, {210.0f, 430.0f + bobL}, 122.0f, 172.0f,
                             -8.0f, -0.25f, 14.0f, WHITE, fourColorMode, true, "PRISM", MAGENTA);
            atlas.drawCard3D(ga::Suit::SPADES, 13, {1070.0f, 430.0f + bobR}, 122.0f, 172.0f,
                             8.0f, 0.25f, 14.0f, WHITE, fourColorMode, true, "GOLD", GOLD);

            ga::ui::drawAlchemyPanel({410, 190, 460, 495}, GOLD);
            ga::ui::drawTextCentered("CHOOSE YOUR TRANSMUTATION", 640.0f, 214, 18, LIGHTGRAY);

            if (ga::ui::drawButton({460, 254, 360, 52}, "New Run",
                                   {38, 110, 68, 255}, {54, 145, 88, 255}, 21)) {
                startRunWithSeed(static_cast<uint64_t>(std::time(nullptr)));
            }
            if (ga::ui::drawButton({460, 322, 360, 52},
                                   activeRunId > 0 ? TextFormat("Continue Run (#%d)", activeRunId) : "No Active Run",
                                   {48, 84, 140, 255}, {68, 115, 185, 255}, 21, activeRunId > 0)) {
                ga::RunStateData rs;
                std::string err;
                if (db.loadRunState(activeRunId, rs, err)) {
                    session.loadFromRunState(rs, catalogs);
                    selectedHandIdx = -1;
                    draggingHandIdx = -1;
                    discardIndices.clear();
                    discardMarkMode = false;
                    boardErrToast.clear();
                    if (rs.runPhase == "SHOP") {
                        shopScreen.enterShop(session, catalogs);
                        state = AppState::SHOP;
                    } else {
                        state = AppState::BOARD;
                        resetAndDealHandAnimations();
                        triggerBossIntroVfx();
                    }
                }
            }
            if (ga::ui::drawButton({460, 390, 360, 52}, "Daily Seed Challenge",
                                   {125, 78, 32, 255}, {165, 105, 45, 255}, 21)) {
                startRunWithSeed(ga::ui::computeDailySeed());
            }
            if (ga::ui::drawButton({460, 458, 360, 52}, "Global Leaderboard",
                                   {75, 62, 128, 255}, {102, 86, 168, 255}, 21)) {
                lbScreen.openLeaderboard(db);
                state = AppState::LEADERBOARD;
            }
            if (ga::ui::drawButton({460, 526, 360, 52}, "Player Analytics",
                                   {42, 95, 115, 255}, {58, 125, 150, 255}, 21)) {
                lbScreen.openAnalytics(db, playerId);
                state = AppState::ANALYTICS;
            }
            if (ga::ui::drawButton({460, 608, 360, 44}, "Logout",
                                   {98, 40, 42, 255}, {134, 54, 56, 255}, 18)) {
                playerId = 0;
                passwordInput.clear();
                state = AppState::LOGIN;
            }

            if (ga::ui::drawButton({34, 730, 220, 42}, "Tutorial (Azrah)",
                                   {52, 70, 96, 255}, {72, 96, 132, 255}, 16)) {
                tutorialScreen.start(catalogs);
                state = AppState::TUTORIAL;
            }

            ga::ui::drawTextCentered("F11: FULLSCREEN   |   M: TOGGLE AUDIO", 640.0f, 755, 16, GRAY);
        }
        // ------------------------------------------------------------
        // 3. AZRAH'S INTERACTIVE TUTORIAL
        // ------------------------------------------------------------
        else if (state == AppState::TUTORIAL) {
            auto tres = tutorialScreen.updateAndDraw(atlas, vfx, sfx, fourColorMode);
            if (tres == ga::TutorialResult::START_FIRST_RUN) {
                startRunWithSeed(static_cast<uint64_t>(std::time(nullptr)));
            } else if (tres == ga::TutorialResult::RETURN_MENU) {
                state = AppState::MENU;
            }
        }
        // ------------------------------------------------------------
        // 4. SHOP
        // ------------------------------------------------------------
        else if (state == AppState::SHOP) {
            if (shopScreen.updateAndDraw(session, db, catalogs, atlas, fourColorMode, &vfx, &sfx) ==
                ga::ShopResult::NEXT_ROUND) {
                selectedHandIdx = -1;
                draggingHandIdx = -1;
                discardIndices.clear();
                discardMarkMode = false;
                state = AppState::BOARD;
                resetAndDealHandAnimations();
                triggerBossIntroVfx();
            }
        }
        // ------------------------------------------------------------
        // 5. LEADERBOARD & ANALYTICS
        // ------------------------------------------------------------
        else if (state == AppState::LEADERBOARD || state == AppState::ANALYTICS) {
            if (lbScreen.updateAndDraw(db, state == AppState::ANALYTICS)) {
                state = AppState::MENU;
            }
        }
        // ------------------------------------------------------------
        // 6. DECK VIEWER
        // ------------------------------------------------------------
        else if (state == AppState::DECK_VIEW) {
            auto cards = session.activeDeckCards();
            ga::ui::drawFullWidthTopBar(72.0f);
            ga::ui::drawTextCentered(TextFormat("RUN DECK (%d CARDS)", static_cast<int>(cards.size())),
                                     640.0f, 22, 28, GOLD);
            if (ga::ui::drawButton({1080, 15, 165, 42}, "Close", {95, 45, 45, 255}, {130, 60, 60, 255}, 18)) {
                state = AppState::BOARD;
            }

            const float cW = 74.0f;
            const float cH = cW / atlas.aspectRatio();
            for (size_t idx = 0; idx < cards.size(); ++idx) {
                int col = static_cast<int>(idx % 13);
                int row = static_cast<int>(idx / 13);
                Rectangle r{44.0f + col * (cW + 16.0f), 92.0f + row * (cH + 20.0f), cW, cH};
                if (r.y + r.height > 785) break;
                bool hov = CheckCollisionPointRec(mouse, r);
                Vector2 center{r.x + r.width * 0.5f, r.y + r.height * 0.5f};
                atlas.drawCard3D(cards[idx].base.suit, cards[idx].base.rankOrder, center,
                                 r.width * (hov ? 1.07f : 1.0f), r.height * (hov ? 1.07f : 1.0f),
                                 0.0f, hov ? ((mouse.x - center.x) / (r.width * 0.5f)) : 0.0f,
                                 hov ? 9.0f : 4.0f, WHITE, fourColorMode, hov,
                                 cards[idx].stamp != ga::StampType::NONE
                                     ? ga::ui::stampShortLabel(cards[idx].stamp) : nullptr,
                                 ga::ui::stampBadgeColor(cards[idx].stamp));
            }
        }
        // ------------------------------------------------------------
        // 7. BOARD / RESOLVING / ROUND_END
        // ------------------------------------------------------------
        else {
            const auto& hand = session.hand();
            float handGap = 16.0f;
            float handTotalW = hand.size() * cardW + (hand.empty() ? 0.0f : (hand.size() - 1) * handGap);
            float handStartX = 435.0f - handTotalW * 0.5f;
            float handY = 602.0f;

            auto baseHandCenter = [&](int idx) -> Vector2 {
                float midOffset = static_cast<float>(idx) - (static_cast<float>(hand.size()) - 1.0f) * 0.5f;
                float arcDrop = midOffset * midOffset * 3.5f;
                return {handStartX + idx * (cardW + handGap) + cardW * 0.5f,
                        handY + cardH * 0.5f + arcDrop};
            };

            int hoveredSlot = -1;
            int hoveredHandIdx = -1;
            for (int i = 0; i < 9; ++i) {
                if (CheckCollisionPointRec(mouse, slotRect(i))) { hoveredSlot = i; break; }
            }

            if (state == AppState::BOARD) {
                if (draggingHandIdx < 0) {
                    for (int i = static_cast<int>(hand.size()) - 1; i >= 0; --i) {
                        auto it = handAnimById.find(hand[i].runCardId);
                        if (it != handAnimById.end() && (it->second.drawDelay > 0.0f || it->second.drawFlip < 0.8f)) {
                            continue;
                        }
                        Vector2 c = baseHandCenter(i);
                        Rectangle hit{c.x - cardW * 0.5f, c.y - cardH * 0.5f - 18.0f, cardW, cardH + 22.0f};
                        if (CheckCollisionPointRec(mouse, hit)) {
                            hoveredHandIdx = i;
                            break;
                        }
                    }

                    if (hoveredHandIdx >= 0) {
                        if (IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
                            if (discardMarkMode) {
                                if (discardIndices.count(hoveredHandIdx)) discardIndices.erase(hoveredHandIdx);
                                else if (discardIndices.size() < 3) discardIndices.insert(hoveredHandIdx);
                            } else {
                                draggingHandIdx = hoveredHandIdx;
                                dragPressMouse = mouse;
                                dragMovedBeyondTap = false;
                                sfx.playPickup();
                            }
                        } else if (IsMouseButtonPressed(MOUSE_RIGHT_BUTTON)) {
                            if (discardIndices.count(hoveredHandIdx)) discardIndices.erase(hoveredHandIdx);
                            else if (discardIndices.size() < 3) discardIndices.insert(hoveredHandIdx);
                        }
                    } else if (IsMouseButtonPressed(MOUSE_LEFT_BUTTON) && selectedHandIdx >= 0 &&
                               hoveredSlot >= 0 && session.canPlaceAt(hoveredSlot)) {
                        executeCardPlacement(selectedHandIdx, hoveredSlot);
                    }
                } else {
                    float dist = std::hypot(mouse.x - dragPressMouse.x, mouse.y - dragPressMouse.y);
                    if (dist > 8.0f) dragMovedBeyondTap = true;

                    if (IsMouseButtonReleased(MOUSE_LEFT_BUTTON)) {
                        if (hoveredSlot >= 0 && session.canPlaceAt(hoveredSlot)) {
                            executeCardPlacement(draggingHandIdx, hoveredSlot);
                        } else if (!dragMovedBeyondTap) {
                            selectedHandIdx = (selectedHandIdx == draggingHandIdx) ? -1 : draggingHandIdx;
                            draggingHandIdx = -1;
                        } else {
                            draggingHandIdx = -1;
                        }
                    }
                }
            } else if (state == AppState::RESOLVING) {
                cascadeTimer += dt;
                if (IsKeyPressed(KEY_SPACE) || IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
                    animatedScore = roundSummary.eval.totalScore;
                    displayedRollingScore = static_cast<double>(animatedScore);
                    cascadeLine = 8;
                    state = AppState::ROUND_END;
                    triggerRoundEndVfx();
                } else if (cascadeTimer >= 0.72f) {
                    cascadeTimer = 0.0f;
                    ++cascadeLine;
                    if (cascadeLine >= 8) {
                        state = AppState::ROUND_END;
                        triggerRoundEndVfx();
                    } else {
                        animatedScore += roundSummary.eval.lines[cascadeLine].finalScore;
                        triggerLineVfx(cascadeLine, cascadeLine % 6);
                    }
                }
            }

            for (auto& d : discardingCards) {
                d.elapsed += dt;
                d.pos.x += d.vel.x * dt;
                d.pos.y += d.vel.y * dt;
                d.vel.y += 420.0f * dt;
                d.rot += d.rotSpeed * dt;
                d.scale = std::max(0.4f, 1.0f - (d.elapsed / d.duration) * 0.45f);
            }
            discardingCards.erase(
                std::remove_if(discardingCards.begin(), discardingCards.end(),
                               [](const DiscardingCardAnim& d) { return d.elapsed >= d.duration; }),
                discardingCards.end());

            displayedRollingScore += (static_cast<double>(animatedScore) - displayedRollingScore) * std::min(1.0f, dt * 12.0f);
            for (float& sp : slotPopScale) sp += (1.0f - sp) * std::min(1.0f, dt * 14.0f);

            int previewCardIdx = (draggingHandIdx >= 0) ? draggingHandIdx : selectedHandIdx;
            bool isPreviewing = (state == AppState::BOARD && previewCardIdx >= 0 &&
                                 hoveredSlot >= 0 && session.canPlaceAt(hoveredSlot));

            ga::BoardEvaluation baseEval = ga::Evaluator::evaluateBoard(session.grid(), session.evalContext());
            ga::BoardEvaluation displayEval = isPreviewing
                ? session.previewPlacement(previewCardIdx, hoveredSlot)
                : ((state == AppState::BOARD) ? baseEval : roundSummary.eval);

            // --- TOP HUD ---
            ga::ui::drawFullWidthTopBar(68.0f);
            ga::ui::drawText(TextFormat("ROUND %d", session.currentRound()), 24, 19, 28, GOLD);
            ga::ui::drawText(TextFormat("$%d", session.gold()), 210, 19, 28, YELLOW);
            ga::ui::drawText(TextFormat("DISCARDS: %d", session.discardsLeft()), 315, 23, 20, ORANGE);

            if (session.evalContext().boss != ga::BossModifier::NONE) {
                DrawRectangleRounded({475, 14, 345, 40}, 0.25f, 4, {105, 22, 28, 255});
                DrawRectangleRoundedLinesEx({475, 14, 345, 40}, 0.25f, 4, 1.5f, RED);
                ga::ui::drawTextCentered(ga::GameSession::bossName(session.evalContext().boss),
                                         647.5f, 27, 13, RAYWHITE);
            }

            if (ga::ui::drawButton({840, 15, 118, 38}, fourColorMode ? "4-Color: ON" : "4-Color: OFF",
                                   fourColorMode ? DARKBLUE : Color{42, 50, 66, 255}, BLUE, 14)) {
                fourColorMode = !fourColorMode;
            }
            if (ga::ui::drawButton({968, 15, 84, 38}, sfx.isMuted() ? "Muted" : "SFX",
                                   sfx.isMuted() ? Color{70, 45, 45, 255} : Color{38, 86, 66, 255},
                                   {58, 115, 88, 255}, 15)) {
                sfx.setMuted(!sfx.isMuted());
            }
            if (state == AppState::BOARD &&
                ga::ui::drawButton({1062, 15, 92, 38}, "Deck", {48, 65, 92, 255}, {68, 90, 128, 255}, 16)) {
                state = AppState::DECK_VIEW;
            }
            if (ga::ui::drawButton({1164, 15, 92, 38}, "Menu", {82, 44, 50, 255}, {114, 58, 66, 255}, 16)) {
                std::string err;
                activeRunId = db.findActiveRunId(playerId, err);
                state = AppState::MENU;
            }

            // --- CHARM BAR ---
            ga::ui::TooltipData hoverTip;
            const auto& charms = session.evalContext().charms;
            for (int slot = 0; slot < 5; ++slot) {
                Rectangle cr{24.0f + slot * 154.0f, 78.0f, 144.0f, 36.0f};
                const ga::ActiveCharm* slotted = nullptr;
                for (const auto& ch : charms) {
                    if (ch.slotIndex == slot) { slotted = &ch; break; }
                }
                bool hov = (slotted != nullptr) && CheckCollisionPointRec(mouse, cr);

                DrawRectangleRounded(cr, 0.22f, 4, hov ? Color{40, 50, 72, 255} : Color{20, 26, 38, 238});
                DrawRectangleRoundedLinesEx(cr, 0.22f, 4, hov ? 2.0f : 1.5f,
                                            slotted ? GOLD : Color{48, 60, 78, 255});
                if (slotted) {
                    const ga::CharmCatalogEntry* catCharm = nullptr;
                    for (const auto& cc : catalogs.charms) {
                        if (cc.charmId == slotted->charmId) { catCharm = &cc; break; }
                    }
                    std::string cName = catCharm ? catCharm->name : "Charm";
                    if (cName.size() > 15) cName = cName.substr(0, 14) + ".";
                    ga::ui::drawTextCentered(cName.c_str(), cr.x + cr.width * 0.5f,
                                             static_cast<int>(cr.y + 11), 13, WHITE);

                    if (hov && catCharm && draggingHandIdx < 0) {
                        hoverTip.active = true;
                        hoverTip.title = catCharm->name;
                        hoverTip.subtitle = slotted->scalingBonus > 0
                            ? TextFormat("Active Charm | Bonus: +%d Chips", slotted->scalingBonus)
                            : "Active Charm";
                        hoverTip.body = catCharm->description;
                        hoverTip.accent = GOLD;
                    }
                } else {
                    ga::ui::drawTextCentered("Empty Charm", cr.x + cr.width * 0.5f,
                                             static_cast<int>(cr.y + 11), 13, GRAY);
                }
            }

            if (!boardErrToast.empty()) {
                ga::ui::drawText(boardErrToast.c_str(), 24, 120, 15, RED);
            }

            // --- PLAYFIELD WITH CAMERA SHAKE ---
            EndMode2D();
            Camera2D shakeCam{};
            shakeCam.offset = {vp.padX + vfx.shakeOffset().x, vp.padY + vfx.shakeOffset().y};
            shakeCam.zoom = 1.0f;
            BeginMode2D(shakeCam);

            ga::ui::drawTransmutationSeal(slotCenter(4), 222.0f, nowSec, 0.10f);

            if (isPreviewing) {
                for (int i = 0; i < 8; ++i) {
                    const auto& ln = displayEval.lines[i];
                    if (ln.slots[0] != hoveredSlot && ln.slots[1] != hoveredSlot && ln.slots[2] != hoveredSlot) {
                        continue;
                    }
                    if (!ln.triggeredPatterns.empty()) {
                        DrawLineEx(slotCenter(ln.slots[0]), slotCenter(ln.slots[2]), 8.0f, Fade(GOLD, 0.30f));
                        DrawLineEx(slotCenter(ln.slots[0]), slotCenter(ln.slots[2]), 3.0f, Fade(YELLOW, 0.85f));
                    }
                }
            }

            const auto& grid = session.grid();
            for (int i = 0; i < 9; ++i) {
                Rectangle r = slotRect(i);
                Vector2 center{r.x + r.width * 0.5f, r.y + r.height * 0.5f};

                if (session.evalContext().boss == ga::BossModifier::CURSED_CENTER && i == 4) {
                    atlas.drawStoneTile(r);
                    DrawRectangleRoundedLinesEx(r, 0.08f, 6, 2.0f, RED);
                    continue;
                }

                if (grid[i].has_value()) {
                    bool hov = (draggingHandIdx < 0 && hoveredSlot == i);
                    float tilt = hov ? std::clamp((mouse.x - center.x) / (cardW * 0.5f), -1.0f, 1.0f) : 0.0f;
                    float s = slotPopScale[i] * (hov ? 1.04f : 1.0f);
                    atlas.drawCard3D(grid[i]->base.suit, grid[i]->base.rankOrder, center,
                                     cardW * s, cardH * s, tilt * 3.0f, tilt, hov ? 9.0f : 5.0f,
                                     WHITE, fourColorMode, hov,
                                     grid[i]->stamp != ga::StampType::NONE
                                         ? ga::ui::stampShortLabel(grid[i]->stamp) : nullptr,
                                     ga::ui::stampBadgeColor(grid[i]->stamp));
                } else {
                    bool canDrop = (state == AppState::BOARD && previewCardIdx >= 0 && hoveredSlot == i);
                    DrawRectangleRounded(r, 0.08f, 6, canDrop ? Color{36, 54, 62, 255} : Color{20, 30, 36, 225});
                    DrawRectangleRoundedLinesEx(r, 0.08f, 6, canDrop ? 3.0f : 2.0f,
                                                canDrop ? GOLD : Color{62, 84, 92, 255});
                    const char* multHint = (i == 4) ? "4X" : ((i == 0 || i == 2 || i == 6 || i == 8) ? "3X" : "2X");
                    ga::ui::drawTextCentered(multHint, center.x, static_cast<int>(center.y - 9),
                                             18, {78, 108, 116, 255});

                    if (canDrop) {
                        const auto& c = hand[previewCardIdx];
                        atlas.drawCard3D(c.base.suit, c.base.rankOrder, center, cardW, cardH,
                                         0.0f, 0.0f, 0.0f, Fade(WHITE, 0.52f), fourColorMode, false);
                    }
                }
            }

            if (state == AppState::RESOLVING && cascadeLine < 8) {
                for (int pos : ga::Evaluator::LINES[cascadeLine]) {
                    DrawRectangleRoundedLinesEx(slotRect(pos), 0.08f, 6, 4.0f, GOLD);
                }
            }

            if (!session.drawPile().empty()) {
                DrawRectangleRounded({deckRect.x + 7, deckRect.y + 8, deckRect.width, deckRect.height},
                                     0.08f, 4, Fade(BLACK, 0.45f));
                atlas.drawCardBack(0, {deckRect.x + 3, deckRect.y + 3, deckRect.width, deckRect.height}, GRAY);
                atlas.drawCardBack(0, deckRect);
            } else {
                DrawRectangleRoundedLinesEx(deckRect, 0.08f, 4, 2.0f, {55, 65, 80, 255});
            }
            ga::ui::drawTextCentered(TextFormat("DECK: %d", static_cast<int>(session.drawPile().size())),
                                     deckCenter.x, static_cast<int>(deckRect.y + deckRect.height + 8),
                                     15, LIGHTGRAY);

            for (const auto& d : discardingCards) {
                float alpha = std::clamp(1.0f - (d.elapsed / d.duration), 0.0f, 1.0f);
                atlas.drawCard3D(d.card.base.suit, d.card.base.rankOrder, d.pos,
                                 cardW * d.scale, cardH * d.scale, d.rot, 0.0f, 8.0f,
                                 Fade(WHITE, alpha), fourColorMode, false,
                                 d.card.stamp != ga::StampType::NONE
                                     ? ga::ui::stampShortLabel(d.card.stamp) : nullptr,
                                 ga::ui::stampBadgeColor(d.card.stamp));
            }

            for (int pass = 0; pass < 2; ++pass) {
                for (int i = 0; i < static_cast<int>(hand.size()); ++i) {
                    bool isDragging = (i == draggingHandIdx);
                    if ((pass == 0 && isDragging) || (pass == 1 && !isDragging)) continue;

                    auto& anim = handAnimById[hand[i].runCardId];
                    if (anim.drawDelay > 0.0f) {
                        anim.drawDelay -= dt;
                        continue;
                    }
                    if (!anim.sfxPlayed) {
                        anim.sfxPlayed = true;
                        sfx.playPickup();
                    }
                    if (anim.drawFlip < 1.0f) {
                        anim.drawFlip = std::min(1.0f, anim.drawFlip + dt * 4.2f);
                    }

                    Vector2 targetPos = baseHandCenter(i);
                    float targetScale = 1.0f;
                    float targetRot = (static_cast<float>(i) - (static_cast<float>(hand.size()) - 1.0f) * 0.5f) * 2.2f;
                    float targetTilt = 0.0f;
                    float targetShadow = 6.0f;

                    if (isDragging) {
                        targetPos = mouse;
                        targetScale = 1.12f;
                        targetRot = std::clamp(mouseDelta.x * 0.65f, -16.0f, 16.0f);
                        targetTilt = std::clamp(mouseDelta.x * 0.05f, -1.0f, 1.0f);
                        targetShadow = 18.0f;
                    } else if (i == selectedHandIdx) {
                        targetPos.y -= 24.0f;
                        targetScale = 1.06f;
                        targetRot = 0.0f;
                        targetShadow = 12.0f;
                    } else if (discardIndices.count(i)) {
                        targetPos.y -= 14.0f;
                    } else if (i == hoveredHandIdx && state == AppState::BOARD) {
                        targetPos.y -= 14.0f;
                        targetScale = 1.06f;
                        targetTilt = std::clamp((mouse.x - targetPos.x) / (cardW * 0.5f), -1.0f, 1.0f);
                        targetRot = targetTilt * 4.5f;
                        targetShadow = 12.0f;
                    }

                    float lerpRate = isDragging ? std::min(1.0f, dt * 28.0f) : std::min(1.0f, dt * 13.0f);
                    anim.pos.x  += (targetPos.x  - anim.pos.x)  * lerpRate;
                    anim.pos.y  += (targetPos.y  - anim.pos.y)  * lerpRate;
                    anim.scale  += (targetScale  - anim.scale)  * lerpRate;
                    anim.rot    += (targetRot    - anim.rot)    * lerpRate;
                    anim.tiltX  += (targetTilt   - anim.tiltX)  * lerpRate;
                    anim.shadow += (targetShadow - anim.shadow) * lerpRate;

                    float wScaled = cardW * anim.scale;
                    float hScaled = cardH * anim.scale;

                    if (anim.drawFlip < 0.5f) {
                        float flipW = std::max(1.0f, wScaled * (1.0f - anim.drawFlip * 2.0f));
                        atlas.drawCardBack3D(0, anim.pos, flipW, hScaled, anim.rot, anim.shadow);
                    } else {
                        float flipFactor = (anim.drawFlip < 1.0f) ? ((anim.drawFlip - 0.5f) * 2.0f) : 1.0f;
                        float flipW = std::max(1.0f, wScaled * flipFactor);
                        bool highlight = isDragging || (i == selectedHandIdx) || (i == hoveredHandIdx);
                        atlas.drawCard3D(
                            hand[i].base.suit, hand[i].base.rankOrder,
                            anim.pos, flipW, hScaled,
                            anim.rot, anim.tiltX, anim.shadow,
                            WHITE, fourColorMode, highlight,
                            hand[i].stamp != ga::StampType::NONE ? ga::ui::stampShortLabel(hand[i].stamp) : nullptr,
                            ga::ui::stampBadgeColor(hand[i].stamp));

                        Rectangle cardBox{anim.pos.x, anim.pos.y, flipW, hScaled};
                        Vector2 cardOrigin{flipW * 0.5f, hScaled * 0.5f};

                        if (i == selectedHandIdx && !isDragging) {
                            DrawRectanglePro(cardBox, cardOrigin, anim.rot, Fade(GOLD, 0.14f));
                        } else if (discardIndices.count(i)) {
                            DrawRectanglePro(cardBox, cardOrigin, anim.rot, Fade(RED, 0.25f));
                            ga::ui::drawTextCentered("DISCARD", anim.pos.x,
                                                     static_cast<int>(anim.pos.y - cardH * 0.5f - 22), 13, RED);
                        }
                    }
                }
            }

            EndMode2D();
            BeginMode2D(uiCam);

            // --- ALCHEMY RIGHT SIDEBAR ---
            ga::ui::drawAlchemyPanel({830, 128, 424, 540}, {75, 110, 125, 255});

            int64_t shownScore = (state == AppState::RESOLVING)
                ? static_cast<int64_t>(std::llround(displayedRollingScore))
                : displayEval.totalScore;
            float progress = std::clamp(
                static_cast<float>(shownScore) / static_cast<float>(std::max<int64_t>(1, session.targetScore())),
                0.0f, 1.0f);

            ga::ui::drawText("BOARD SCORE", 854, 146, 15, LIGHTGRAY);
            ga::ui::drawText(TextFormat("%lld / %lld", static_cast<long long>(shownScore),
                                        static_cast<long long>(session.targetScore())),
                             854, 168, 27, shownScore >= session.targetScore() ? GREEN : SKYBLUE);

            DrawRectangleRounded({854, 204, 376, 16}, 0.5f, 4, {10, 14, 22, 255});
            if (progress > 0.0f) {
                DrawRectangleRounded({854, 204, 376.0f * progress, 16}, 0.5f, 4,
                                     shownScore >= session.targetScore() ? GREEN : GOLD);
            }

            DrawLine(854, 234, 1230, 234, Fade(GOLD, 0.25f));
            ga::ui::drawTextCentered(isPreviewing ? "NEW PATTERNS PREVIEW" : "ACHIEVED PATTERNS",
                                     1042.0f, 248, 18, isPreviewing ? GOLD : SKYBLUE);

            static const char* lineNames[8] = {"Row 1", "Row 2", "Row 3", "Col 1", "Col 2", "Col 3", "Diag 1", "Diag 2"};
            int listY = 282;
            int64_t rawOnlyTotal = 0;
            int shownCount = 0;

            for (int i = 0; i < 8; ++i) {
                const auto& ln = displayEval.lines[i];
                if (ln.triggeredPatterns.empty()) {
                    if (!ln.disabledByBoss) rawOnlyTotal += ln.finalScore;
                    continue;
                }

                bool newlyTriggered = isPreviewing &&
                    (ln.triggeredPatterns.size() > baseEval.lines[i].triggeredPatterns.size() ||
                     ln.finalScore > baseEval.lines[i].finalScore);

                if (listY + 46 > 620) break;
                Color pillBg = (state == AppState::RESOLVING && i == cascadeLine)
                    ? Color{78, 62, 24, 255}
                    : (newlyTriggered ? Color{30, 62, 54, 255} : Color{26, 34, 50, 255});

                DrawRectangleRounded({854.0f, static_cast<float>(listY), 376.0f, 44.0f}, 0.16f, 4, pillBg);
                if (newlyTriggered) {
                    DrawRectangleRoundedLinesEx({854.0f, static_cast<float>(listY), 376.0f, 44.0f},
                                                0.16f, 4, 1.5f, GOLD);
                }

                std::string patStr;
                for (size_t p = 0; p < ln.triggeredPatterns.size(); ++p) {
                    if (p > 0) patStr += " + ";
                    patStr += ga::Evaluator::patternName(ln.triggeredPatterns[p]);
                }

                ga::ui::drawText(lineNames[i], 866, listY + 6, 15, newlyTriggered ? GOLD : LIGHTGRAY);
                ga::ui::drawText(TextFormat("%d x %d", ln.totalChips, ln.additiveMult),
                                 936, listY + 6, 14, ORANGE);
                ga::ui::drawText(patStr.c_str(), 866, listY + 24, 13, SKYBLUE);

                std::string scoreTxt = TextFormat("+%lld", static_cast<long long>(ln.finalScore));
                int sw = ga::ui::measureText(scoreTxt.c_str(), 18);
                ga::ui::drawText(scoreTxt.c_str(), 1218 - sw, listY + 12, 18, WHITE);

                listY += 50;
                ++shownCount;
            }

            if (shownCount == 0) {
                ga::ui::drawTextCentered("No patterns forged yet.", 1042.0f, 325, 18, GRAY);
                ga::ui::drawTextCentered("Drag cards onto the 3x3 grid", 1042.0f, 355, 14, {120, 136, 156, 255});
                ga::ui::drawTextCentered("to build Runs, Flushes & Alchemy.", 1042.0f, 376, 14, {120, 136, 156, 255});
            }

            if (rawOnlyTotal > 0) {
                ga::ui::drawTextCentered(
                    TextFormat("Raw Card Lines: +%lld", static_cast<long long>(rawOnlyTotal)),
                    1042.0f, 636, 15, GRAY);
            }

            if (state == AppState::BOARD) {
                if (ga::ui::drawButton({830, 686, 200, 48},
                                       TextFormat("Discard (%d)", static_cast<int>(discardIndices.size())),
                                       MAROON, RED, 18, !discardIndices.empty() && session.discardsLeft() > 0)) {
                    std::vector<int> list(discardIndices.begin(), discardIndices.end());
                    std::vector<DiscardingCardAnim> launched;
                    for (int idx : list) {
                        if (idx >= 0 && idx < static_cast<int>(hand.size())) {
                            DiscardingCardAnim d;
                            d.card = hand[idx];
                            auto it = handAnimById.find(d.card.runCardId);
                            d.pos = (it != handAnimById.end()) ? it->second.pos : baseHandCenter(idx);
                            d.vel = {static_cast<float>(GetRandomValue(640, 860)),
                                     static_cast<float>(GetRandomValue(-360, -180))};
                            d.rot = (it != handAnimById.end()) ? it->second.rot : 0.0f;
                            d.rotSpeed = static_cast<float>(GetRandomValue(220, 460));
                            d.scale = 1.0f;
                            launched.push_back(d);
                        }
                    }
                    if (session.discardCards(list)) {
                        for (const auto& d : launched) discardingCards.push_back(d);
                        discardIndices.clear();
                        discardMarkMode = false;
                        selectedHandIdx = -1;
                        draggingHandIdx = -1;
                        syncHandDrawAnimations(0.14f);
                        sfx.playPlace();
                    }
                }

                if (ga::ui::drawButton({1042, 686, 212, 48},
                                       discardMarkMode ? "Mark Mode: ON" : "Mark Discard",
                                       discardMarkMode ? Color{145, 45, 55, 255} : Color{45, 58, 82, 255},
                                       {175, 60, 72, 255}, 17)) {
                    discardMarkMode = !discardMarkMode;
                }
            }
            ga::ui::drawTextCentered("DRAG OR TAP TO PLACE   |   MARK DISCARD / RIGHT-CLICK   |   M: MUTE   |   F11: FULLSCREEN",
                                     435.0f, 764, 14, GRAY);

            // --- ROUND END BACKDROP + VFX + CENTERED ALCHEMY POPUP ---
            if (state == AppState::ROUND_END) {
                ga::ui::drawFullScreenDim(0.72f);
            }

            EndMode2D();
            BeginMode2D(shakeCam);
            vfx.draw();
            EndMode2D();
            BeginMode2D(uiCam);

            if (state == AppState::ROUND_END) {
                Color modalAccent = roundSummary.cleared ? GOLD : RED;
                ga::ui::drawAlchemyPanel({310, 190, 660, 385}, modalAccent);

                const char* heading = !roundSummary.cleared ? "TRANSMUTATION FAILED"
                    : (session.currentRound() == 9 ? "FINAL BOSS CONQUERED!" : "ROUND CLEARED!");
                ga::ui::drawTextCentered(heading, 640.0f, 224, 34, roundSummary.cleared ? GOLD : RED);
                DrawLine(370, 272, 910, 272, Fade(modalAccent, 0.35f));

                ga::ui::drawTextCentered(
                    TextFormat("BOARD: %lld   /   TARGET: %lld",
                               static_cast<long long>(roundSummary.eval.totalScore),
                               static_cast<long long>(session.targetScore())),
                    640.0f, 294, 22, WHITE);

                if (roundSummary.cleared) {
                    ga::ui::drawTextCentered(
                        TextFormat("GOLD EARNED: +$%d", roundSummary.totalGoldEarned),
                        640.0f, 344, 23, YELLOW);
                    ga::ui::drawTextCentered(
                        TextFormat("Base $%d  +  Discards $%d  +  Interest $%d  +  Charms $%d",
                                   roundSummary.baseGold, roundSummary.discardBonusGold,
                                   roundSummary.interestGold, roundSummary.charmBonusGold),
                        640.0f, 378, 15, LIGHTGRAY);

                    if (!roundSummary.shatteredRunCardIds.empty()) {
                        ga::ui::drawTextCentered(
                            TextFormat("%d PRISM CARD(S) SHATTERED!",
                                       static_cast<int>(roundSummary.shatteredRunCardIds.size())),
                            640.0f, 412, 17, MAGENTA);
                    }

                    if (session.currentRound() == 9) {
                        if (ga::ui::drawButton({390, 472, 230, 54}, "Endless Shop ->",
                                               {38, 110, 65, 255}, {52, 145, 88, 255}, 19)) {
                            shopScreen.enterShop(session, catalogs);
                            state = AppState::SHOP;
                        }
                        if (ga::ui::drawButton({660, 472, 230, 54}, "Claim Victory",
                                               {118, 86, 34, 255}, {154, 114, 48, 255}, 19)) {
                            lbScreen.openLeaderboard(db);
                            state = AppState::LEADERBOARD;
                        }
                    } else {
                        if (ga::ui::drawButton({515, 472, 250, 54}, "Enter Shop ->",
                                               {38, 110, 65, 255}, {52, 145, 88, 255}, 20)) {
                            shopScreen.enterShop(session, catalogs);
                            state = AppState::SHOP;
                        }
                    }
                } else {
                    ga::ui::drawTextCentered(
                        TextFormat("FINAL RUN SCORE: %lld", static_cast<long long>(session.totalRunScore())),
                        640.0f, 355, 24, SKYBLUE);
                    ga::ui::drawTextCentered("Your run has been etched into the Hall of Alchemists.",
                                             640.0f, 395, 16, LIGHTGRAY);
                    if (ga::ui::drawButton({500, 472, 280, 54}, "View Leaderboard",
                                           {52, 84, 140, 255}, {72, 115, 185, 255}, 20)) {
                        lbScreen.openLeaderboard(db);
                        state = AppState::LEADERBOARD;
                    }
                }
            }

            if (state == AppState::BOARD) {
                ga::ui::drawCursorTooltip(hoverTip);
            }
        }

        EndMode2D();
        EndTextureMode();

        BeginDrawing();
        ClearBackground({7, 10, 16, 255});
        DrawTexturePro(canvas.texture,
                       {0.0f, 0.0f, static_cast<float>(canvas.texture.width), -static_cast<float>(canvas.texture.height)},
                       {0.0f, 0.0f, static_cast<float>(GetScreenWidth()), static_cast<float>(GetScreenHeight())},
                       {0.0f, 0.0f}, 0.0f, WHITE);
        EndDrawing();
    }

    ga::ui::unloadGameFont();
    UnloadRenderTexture(canvas);
    CloseWindow();
    return 0;
}