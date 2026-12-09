#pragma once
#include "db/DatabaseManager.hpp"
#include <vector>

namespace ga {

class LeaderboardScreen {
public:
    void openLeaderboard(DatabaseManager& db);
    void openAnalytics(DatabaseManager& db, int playerId);

    // Returns true if user clicked "Back to Menu"
    bool updateAndDraw(DatabaseManager& db, bool analyticsMode);

private:
    std::vector<LeaderboardEntry> entries_;
    int selectedRunId_ = 0;
    RunBuildDetails buildDetails_;
    PlayerAnalytics analytics_;
    std::string error_;
};

} // namespace ga