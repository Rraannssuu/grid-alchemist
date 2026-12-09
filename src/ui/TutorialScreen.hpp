#pragma once
#include "core/Evaluator.hpp"
#include "core/GameTypes.hpp"
#include "ui/CardAtlas.hpp"
#include "ui/SoundEffects.hpp"
#include "ui/VfxManager.hpp"
#include "raylib.h"
#include <array>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace ga {

enum class TutorialResult {
    STAY,
    START_FIRST_RUN,
    RETURN_MENU
};

class TutorialScreen {
public:
    TutorialScreen() = default;
    ~TutorialScreen();

    TutorialScreen(const TutorialScreen&) = delete;
    TutorialScreen& operator=(const TutorialScreen&) = delete;

    void loadPortrait(const std::string& path = "assets/icons/azrah.png");
    void start(const CatalogBundle& catalogs);

    TutorialResult updateAndDraw(const CardAtlas& atlas, VfxManager& vfx,
                                 SoundEffects& sfx, bool fourColorMode);

private:
    enum class Step : int {
        INTRO = 0,
        GRID_AND_VALUES,
        TASK_PLACE_CORNER,
        PATTERN_STACKING,
        TASK_DISCARD,
        TASK_FINISH_CASCADE,
        BOSSES_AND_ECONOMY,
        SHOP_OVERVIEW
    };

    CardInstance makeCard(const CatalogBundle& catalogs, Suit suit, int rankOrder,
                          StampType stamp = StampType::NONE) const;
    void enterStep(Step s);
    void drawAzrahPortrait(Rectangle frame, float bobY) const;
    void drawTypewriterBody(int x, int y, int maxW, int fontSize, const std::string& text) const;

    Texture2D azrahTex_{};
    bool azrahLoaded_ = false;
    CatalogBundle catalogs_{};

    Step step_ = Step::INTRO;
    std::string dialogue_;
    float textTimer_ = 0.0f;
    int revealedChars_ = 0;

    // Interactive tutorial board state
    std::array<std::optional<CardInstance>, 9> grid_{};
    std::vector<CardInstance> hand_;
    int selectedHandIdx_ = -1;
    int draggingHandIdx_ = -1;
    Vector2 dragStart_{};
    bool dragMoved_ = false;
    std::set<int> discardMarked_;
    bool actionCompleted_ = false;

    // Cascade preview on Step 5
    bool cascading_ = false;
    int cascadeLine_ = 0;
    float cascadeTimer_ = 0.0f;
    BoardEvaluation lastEval_{};
};

} // namespace ga