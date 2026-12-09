#pragma once
#include "core/Types.hpp"
#include "raylib.h"
#include <array>
#include <string>

namespace ga {

class CardAtlas {
public:
    CardAtlas() = default;
    ~CardAtlas();

    CardAtlas(const CardAtlas&) = delete;
    CardAtlas& operator=(const CardAtlas&) = delete;

    // For your sheet: cols = 15, rows = 6
    bool loadSpriteSheet(const std::string& path, int cols = 15, int rows = 6);

    void drawCard(Suit suit, int rankOrder, Rectangle destRect,
                  Color tint = WHITE, bool fourColorDeck = false) const;

    void drawCard3D(Suit suit, int rankOrder, Vector2 center, float w, float h,
                    float rotationDeg, float tiltX, float shadowDist,
                    Color tint = WHITE, bool fourColorDeck = false,
                    bool showSheen = false,
                    const char* stampText = nullptr, Color stampColor = BLANK) const;

    // Built-in extras from Col 1 of your sheet
    void drawBlankCard(Rectangle destRect, Color tint = WHITE) const;
    void drawStoneTile(Rectangle destRect, Color tint = WHITE) const;
    void drawCardBack(int styleIndex /*0=Red,1=Blue,2=Orange,3=Green*/,
                      Rectangle destRect, Color tint = WHITE) const;
    void drawCardBack3D(int styleIndex, Vector2 center, float w, float h,
                        float rotationDeg, float shadowDist, Color tint = WHITE) const;                  

    bool isLoaded() const { return loaded_; }
    float aspectRatio() const;

private:
    void drawCell(int col, int row, Rectangle destRect, Color tint) const;

    Texture2D sheet_{};
    bool loaded_ = false;
    int cellW_ = 0;
    int cellH_ = 0;

    // Standard 2-color rows: SPADES=1, HEARTS=0, DIAMONDS=2, CLUBS=3
    std::array<int, 4> standardSuitRow_ = {1, 0, 2, 3};
    // Optional 4-color deck rows: SPADES=1, HEARTS=0, DIAMONDS=4(Orange), CLUBS=5(Blue)
    std::array<int, 4> fourColorSuitRow_ = {1, 0, 4, 5};
};

} // namespace ga