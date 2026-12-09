#include "ui/CardAtlas.hpp"
#include "ui/UiHelpers.hpp"
#include <algorithm>
#include <cmath>

namespace ga {

CardAtlas::~CardAtlas() {
    if (loaded_) {
        UnloadTexture(sheet_);
        loaded_ = false;
    }
}

bool CardAtlas::loadSpriteSheet(const std::string& path, int cols, int rows) {
    if (loaded_) {
        UnloadTexture(sheet_);
        loaded_ = false;
    }
    if (!FileExists(path.c_str()) || cols <= 0 || rows <= 0) {
        return false;
    }

    sheet_ = LoadTexture(path.c_str());
    if (sheet_.id == 0) return false;

    SetTextureFilter(sheet_, TEXTURE_FILTER_POINT);

    cellW_ = sheet_.width / cols;
    cellH_ = sheet_.height / rows;
    loaded_ = (cellW_ > 0 && cellH_ > 0);
    return loaded_;
}

float CardAtlas::aspectRatio() const {
    if (!loaded_ || cellH_ == 0) return 0.71f;
    return static_cast<float>(cellW_) / static_cast<float>(cellH_);
}

void CardAtlas::drawCell(int col, int row, Rectangle destRect, Color tint) const {
    if (!loaded_) return;
    Rectangle src{
        static_cast<float>(col * cellW_),
        static_cast<float>(row * cellH_),
        static_cast<float>(cellW_),
        static_cast<float>(cellH_)
    };
    DrawTexturePro(sheet_, src, destRect, {0.0f, 0.0f}, 0.0f, tint);
}

void CardAtlas::drawCard(Suit suit, int rankOrder, Rectangle destRect,
                         Color tint, bool fourColorDeck) const {
    int sIdx = static_cast<int>(suit);
    int row = fourColorDeck ? fourColorSuitRow_[sIdx] : standardSuitRow_[sIdx];
    int col = std::clamp(rankOrder, 1, 13) + 1; // A(1)->col 2 ... K(13)->col 14
    drawCell(col, row, destRect, tint);
}

void CardAtlas::drawCard3D(Suit suit, int rankOrder, Vector2 center, float w, float h,
                           float rotationDeg, float tiltX, float shadowDist,
                           Color tint, bool fourColorDeck, bool showSheen,
                           const char* stampText, Color stampColor) const {
    if (!loaded_) return;

    float squeeze = 1.0f - std::min(0.14f, std::abs(tiltX) * 0.10f);
    float drawW = w * squeeze;
    float drawH = h;
    Vector2 origin{drawW * 0.5f, drawH * 0.5f};

    // 1. Floating drop shadow
    if (shadowDist > 0.1f) {
        float shadowAlpha = 0.44f * (static_cast<float>(tint.a) / 255.0f);
        DrawRectanglePro(
            {center.x + shadowDist * 0.55f, center.y + shadowDist, drawW, drawH},
            origin, rotationDeg, Fade(BLACK, shadowAlpha));
    }

    // 2. Cardstock 3D bottom rim thickness
    DrawRectanglePro(
        {center.x, center.y + 3.5f, drawW, drawH},
        origin, rotationDeg, {135, 142, 160, tint.a});

    // 3. Card Face Sprite
    int sIdx = static_cast<int>(suit);
    int row = fourColorDeck ? fourColorSuitRow_[sIdx] : standardSuitRow_[sIdx];
    int col = std::clamp(rankOrder, 1, 13) + 1;

    Rectangle src{
        static_cast<float>(col * cellW_),
        static_cast<float>(row * cellH_),
        static_cast<float>(cellW_),
        static_cast<float>(cellH_)
    };
    Rectangle dst{center.x, center.y, drawW, drawH};
    DrawTexturePro(sheet_, src, dst, origin, rotationDeg, tint);

    // 4. Specular 3D Sheen on hover / drag
    if (showSheen) {
        float sheenW = drawW * 0.24f;
        DrawRectanglePro(
            {center.x + tiltX * (drawW * 0.28f), center.y, sheenW, drawH * 0.94f},
            {sheenW * 0.5f, drawH * 0.47f},
            rotationDeg + 14.0f, Fade(WHITE, 0.14f));
    }

    // 5. Stamp badge (rotates cleanly with the card)
    if (stampText && stampText[0] != '\0') {
        float badgeH = 17.0f;
        DrawRectanglePro(
            {center.x, center.y, drawW, badgeH},
            {drawW * 0.5f, badgeH - drawH * 0.5f},
            rotationDeg, Fade(BLACK, 0.84f));

        Vector2 txtSize = MeasureTextEx(ui::gameFont(), stampText, 12.0f, 1.0f);
        DrawTextPro(ui::gameFont(), stampText, center,
                    {txtSize.x * 0.5f, 14.5f - drawH * 0.5f},
                    rotationDeg, 12.0f, 1.0f, stampColor);
    }
}

void CardAtlas::drawBlankCard(Rectangle destRect, Color tint) const {
    drawCell(1, 0, destRect, tint);
}

void CardAtlas::drawStoneTile(Rectangle destRect, Color tint) const {
    drawCell(1, 1, destRect, tint);
}

void CardAtlas::drawCardBack(int styleIndex, Rectangle destRect, Color tint) const {
    int row = 2 + std::clamp(styleIndex, 0, 3); // Rows 2..5
    drawCell(1, row, destRect, tint);
}

void CardAtlas::drawCardBack3D(int styleIndex, Vector2 center, float w, float h,
                               float rotationDeg, float shadowDist, Color tint) const {
    if (!loaded_ || w <= 0.5f) return;
    Vector2 origin{w * 0.5f, h * 0.5f};

    if (shadowDist > 0.1f) {
        float shadowAlpha = 0.44f * (static_cast<float>(tint.a) / 255.0f);
        DrawRectanglePro(
            {center.x + shadowDist * 0.55f, center.y + shadowDist, w, h},
            origin, rotationDeg, Fade(BLACK, shadowAlpha));
    }
    DrawRectanglePro({center.x, center.y + 3.0f, w, h}, origin, rotationDeg, {135, 142, 160, tint.a});

    int row = 2 + std::clamp(styleIndex, 0, 3);
    Rectangle src{
        static_cast<float>(1 * cellW_),
        static_cast<float>(row * cellH_),
        static_cast<float>(cellW_),
        static_cast<float>(cellH_)
    };
    DrawTexturePro(sheet_, src, {center.x, center.y, w, h}, origin, rotationDeg, tint);
}

} // namespace ga