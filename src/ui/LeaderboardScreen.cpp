#include "ui/LeaderboardScreen.hpp"
#include "ui/UiHelpers.hpp"
#include "raylib.h"

namespace ga {

void LeaderboardScreen::openLeaderboard(DatabaseManager& db) {
    error_.clear();
    entries_ = db.loadLeaderboard(12, error_);
    selectedRunId_ = 0;
    buildDetails_ = RunBuildDetails{};
    if (!entries_.empty()) {
        selectedRunId_ = entries_[0].runId;
        buildDetails_ = db.loadRunBuildDetails(selectedRunId_, error_);
    }
}

void LeaderboardScreen::openAnalytics(DatabaseManager& db, int playerId) {
    error_.clear();
    analytics_ = db.loadPlayerAnalytics(playerId, error_);
}

bool LeaderboardScreen::updateAndDraw(DatabaseManager& db, bool analyticsMode) {
    ui::drawFullWidthTopBar(74.0f);
    ui::drawText(analyticsMode ? "ALCHEMIST LEDGER (PLAYER ANALYTICS)"
                               : "HALL OF ALCHEMISTS (LEADERBOARD)",
                 30, 22, 26, GOLD);

    bool back = ui::drawButton({1055, 16, 195, 42}, "<- Back to Menu",
                               {60, 70, 95, 255}, {80, 95, 130, 255}, 18);

    if (!error_.empty()) {
        ui::drawTextCentered(error_.c_str(), 640.0f, 88, 18, RED);
    }

    if (analyticsMode) {
        ui::drawAlchemyPanel({190, 120, 900, 560}, GOLD);
        ui::drawTextCentered(TextFormat("ALCHEMIST: %s", analytics_.username.c_str()), 640.0f, 156, 32, GOLD);
        DrawLine(250, 206, 1030, 206, Fade(GOLD, 0.3f));

        struct StatRow { const char* label; std::string val; Color col; };
        StatRow rows[6] = {
            {"Highest Run Score",      TextFormat("%lld", static_cast<long long>(analytics_.highScore)), GOLD},
            {"Victories (Round 9+)",   TextFormat("%d", analytics_.totalWins), GREEN},
            {"Total Runs Started",     TextFormat("%d", analytics_.totalRuns), LIGHTGRAY},
            {"Avg Score Per Board",    TextFormat("%.1f", analytics_.avgBoardScore), SKYBLUE},
            {"Total Gold Spent",       TextFormat("$%lld", static_cast<long long>(analytics_.totalGoldSpent)), YELLOW},
            {"Favorite Charm",         TextFormat("%s (%dx)", analytics_.favoriteCharm.c_str(),
                                                  analytics_.favoriteCharmCount), ORANGE}
        };

        for (int i = 0; i < 6; ++i) {
            int y = 236 + i * 68;
            DrawRectangleRounded({240.0f, static_cast<float>(y), 800.0f, 52.0f}, 0.2f, 4, {24, 32, 46, 255});
            ui::drawText(rows[i].label, 268, y + 15, 20, LIGHTGRAY);
            int vw = ui::measureText(rows[i].val.c_str(), 22);
            ui::drawText(rows[i].val.c_str(), 1012 - vw, y + 14, 22, rows[i].col);
        }
    } else {
        ui::drawText("Select any run to inspect its Charms, Pattern Tomes & Boards:", 30, 94, 17, LIGHTGRAY);
        Vector2 mouse = ui::mousePos();

        for (size_t i = 0; i < entries_.size(); ++i) {
            const auto& e = entries_[i];
            Rectangle row{30.0f, 128.0f + i * 50.0f, 710.0f, 44.0f};
            bool selected = (e.runId == selectedRunId_);
            bool hov = CheckCollisionPointRec(mouse, row);

            DrawRectangleRounded(row, 0.16f, 4,
                                 selected ? Color{50, 66, 94, 255}
                                          : (hov ? Color{36, 46, 66, 255} : Color{22, 28, 42, 240}));
            DrawRectangleRoundedLinesEx(row, 0.16f, 4, selected ? 2.0f : 1.0f,
                                        selected ? GOLD : Color{55, 68, 92, 255});

            ui::drawText(TextFormat("#%d", static_cast<int>(i + 1)), 44, static_cast<int>(row.y + 12), 18, GOLD);
            ui::drawText(e.username.c_str(), 94, static_cast<int>(row.y + 12), 18, WHITE);
            ui::drawText(TextFormat("%lld pts", static_cast<long long>(e.totalScore)),
                         290, static_cast<int>(row.y + 12), 18, SKYBLUE);
            ui::drawText(TextFormat("R%d", e.roundReached), 460, static_cast<int>(row.y + 12), 18, LIGHTGRAY);
            ui::drawText(e.status.c_str(), 525, static_cast<int>(row.y + 12), 16,
                         e.status == "WON" ? GREEN : RED);
            ui::drawText(TextFormat("%d Charms", e.activeCharms), 615, static_cast<int>(row.y + 12), 16, ORANGE);

            if (hov && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
                selectedRunId_ = e.runId;
                buildDetails_ = db.loadRunBuildDetails(selectedRunId_, error_);
            }
        }

        ui::drawAlchemyPanel({765, 128, 485, 620}, SKYBLUE);
        ui::drawTextCentered(TextFormat("BUILD INSPECTOR (RUN #%d)", selectedRunId_), 1007.5f, 150, 21, GOLD);
        DrawLine(795, 184, 1220, 184, Fade(SKYBLUE, 0.3f));

        int y = 200;
        ui::drawText("CHARMS:", 795, y, 18, ORANGE); y += 26;
        if (buildDetails_.charms.empty()) {
            ui::drawText("- None", 810, y, 16, GRAY); y += 22;
        } else {
            for (const auto& c : buildDetails_.charms) {
                ui::drawText(c.scalingBonus > 0
                                 ? TextFormat("- %s (+%d)", c.charmName.c_str(), c.scalingBonus)
                                 : TextFormat("- %s", c.charmName.c_str()),
                             810, y, 16, WHITE);
                y += 22;
            }
        }

        y += 12;
        ui::drawText("UPGRADED PATTERNS:", 795, y, 18, SKYBLUE); y += 26;
        if (buildDetails_.patternLevels.empty()) {
            ui::drawText("- All Level 1", 810, y, 16, GRAY); y += 22;
        } else {
            for (const auto& pl : buildDetails_.patternLevels) {
                ui::drawText(TextFormat("- %s (Lv.%d)", pl.first.c_str(), pl.second), 810, y, 16, WHITE);
                y += 22;
            }
        }

        y += 12;
        ui::drawText("ROUND HISTORY:", 795, y, 18, GREEN); y += 26;
        for (const auto& b : buildDetails_.boards) {
            if (y > 710) break;
            ui::drawText(TextFormat("R%d: %lld pts (Best %lld)",
                                    b.roundNumber, static_cast<long long>(b.boardScore),
                                    static_cast<long long>(b.bestLineScore)),
                         810, y, 15, LIGHTGRAY);
            y += 22;
        }
    }

    return back;
}

} // namespace ga