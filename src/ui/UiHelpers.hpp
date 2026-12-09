#pragma once
#include "core/GameTypes.hpp"
#include "raylib.h"
#include <algorithm>
#include <cmath>
#include <ctime>
#include <string>
#include <vector>

namespace ga::ui {

inline constexpr int VIRTUAL_W = 1280;
inline constexpr int VIRTUAL_H = 800;

struct ViewportInfo {
    int virtualW = VIRTUAL_W;
    int virtualH = VIRTUAL_H;
    float scale = 1.0f;
    float padX = 0.0f;
    float padY = 0.0f;
};

inline ViewportInfo& viewport() {
    static ViewportInfo vp;
    return vp;
}

inline void updateViewport(int windowW, int windowH) {
    if (windowW <= 0 || windowH <= 0) return;
    float winAspect = static_cast<float>(windowW) / static_cast<float>(windowH);
    float baseAspect = static_cast<float>(VIRTUAL_W) / static_cast<float>(VIRTUAL_H);

    int vw = VIRTUAL_W;
    int vh = VIRTUAL_H;
    if (winAspect >= baseAspect) {
        vh = VIRTUAL_H;
        vw = std::max(VIRTUAL_W, static_cast<int>(std::lround(static_cast<float>(VIRTUAL_H) * winAspect)));
    } else {
        vw = VIRTUAL_W;
        vh = std::max(VIRTUAL_H, static_cast<int>(std::lround(static_cast<float>(VIRTUAL_W) / winAspect)));
    }

    viewport().virtualW = vw;
    viewport().virtualH = vh;
    viewport().scale = static_cast<float>(windowW) / static_cast<float>(vw);
    viewport().padX = (static_cast<float>(vw) - VIRTUAL_W) * 0.5f;
    viewport().padY = (static_cast<float>(vh) - VIRTUAL_H) * 0.5f;
}

inline Vector2 mousePos() {
    Vector2 raw = GetMousePosition();
    const auto& vp = viewport();
    return {
        (raw.x / vp.scale) - vp.padX,
        (raw.y / vp.scale) - vp.padY
    };
}

// ============================================================
// GLOBAL FONT SYSTEM (upheavtt.ttf)
// ============================================================

inline Font& gameFontStorage() {
    static Font f{};
    return f;
}

inline bool& gameFontLoaded() {
    static bool loaded = false;
    return loaded;
}

inline Font gameFont() {
    return gameFontLoaded() ? gameFontStorage() : GetFontDefault();
}

inline void loadGameFont(const std::string& path, int baseSize = 48) {
    if (gameFontLoaded()) {
        UnloadFont(gameFontStorage());
        gameFontLoaded() = false;
    }
    if (FileExists(path.c_str())) {
        Font f = LoadFontEx(path.c_str(), baseSize, nullptr, 0);
        if (f.texture.id != 0) {
            SetTextureFilter(f.texture, TEXTURE_FILTER_BILINEAR);
            gameFontStorage() = f;
            gameFontLoaded() = true;
            return;
        }
    }
}

inline void unloadGameFont() {
    if (gameFontLoaded()) {
        UnloadFont(gameFontStorage());
        gameFontLoaded() = false;
    }
}

inline int measureText(const char* text, int fontSize) {
    float sz = static_cast<float>(fontSize) * 0.88f;
    float sp = std::max(1.0f, sz * 0.06f);
    return static_cast<int>(MeasureTextEx(gameFont(), text, sz, sp).x);
}

inline void drawText(const char* text, int posX, int posY, int fontSize, Color color) {
    float sz = static_cast<float>(fontSize) * 0.88f;
    float sp = std::max(1.0f, sz * 0.06f);
    DrawTextEx(gameFont(), text, {static_cast<float>(posX), static_cast<float>(posY)}, sz, sp, color);
}

inline void drawTextCentered(const char* text, float centerX, int posY, int fontSize, Color color) {
    int w = measureText(text, fontSize);
    drawText(text, static_cast<int>(centerX - w * 0.5f), posY, fontSize, color);
}

// ============================================================
// ALCHEMY THEME PRIMITIVES
// ============================================================

inline void drawAlchemyBackdrop(float timeSec) {
    const auto& vp = viewport();
    float w = static_cast<float>(vp.virtualW);
    float h = static_cast<float>(vp.virtualH);

    DrawRectangleGradientV(0, 0, vp.virtualW, vp.virtualH, {13, 24, 28, 255}, {7, 10, 16, 255});
    DrawCircleGradient({w * 0.5f, h * 0.5f}, std::max(w, h) * 0.45f,
                       Fade(Color{22, 68, 66, 255}, 0.24f), BLANK);

    DrawRectangleLinesEx({8, 8, w - 16.0f, h - 16.0f}, 1.5f, Fade(GOLD, 0.16f));
    DrawRectangleLinesEx({14, 14, w - 28.0f, h - 28.0f}, 1.0f, Fade(SKYBLUE, 0.08f));

    for (int i = 0; i < 28; ++i) {
        float phase = static_cast<float>(i) * 1.73f;
        float speed = 9.0f + (i % 5) * 4.0f;
        float px = std::fmod(static_cast<float>(i * 97 + 45) + std::sin(timeSec * 0.45f + phase) * 26.0f, w);
        if (px < 0.0f) px += w;
        float py = h - std::fmod(timeSec * speed + i * 53.0f, h);
        float r = 1.4f + (i % 3) * 0.7f;
        Color col = (i % 3 == 0) ? Fade(GOLD, 0.24f) : Fade(Color{110, 225, 205, 255}, 0.16f);
        DrawCircleV({px, py}, r, col);
    }
}

inline void drawFullWidthTopBar(float height) {
    const auto& vp = viewport();
    float left = -vp.padX - 4.0f;
    float top = -vp.padY - 4.0f;
    float fullW = static_cast<float>(vp.virtualW) + 8.0f;
    DrawRectangle(static_cast<int>(left), static_cast<int>(top),
                  static_cast<int>(fullW), static_cast<int>(height + vp.padY + 4.0f), {11, 15, 22, 238});
    DrawLine(static_cast<int>(left), static_cast<int>(height),
             static_cast<int>(left + fullW), static_cast<int>(height), Fade(GOLD, 0.40f));
}

inline void drawFullScreenDim(float alpha) {
    const auto& vp = viewport();
    DrawRectangle(static_cast<int>(-vp.padX - 4), static_cast<int>(-vp.padY - 4),
                  vp.virtualW + 8, vp.virtualH + 8, Fade(BLACK, alpha));
}

inline void drawTransmutationSeal(Vector2 center, float radius, float timeSec, float alpha = 0.14f) {
    DrawCircleLinesV(center, radius, Fade(GOLD, alpha));
    DrawCircleLinesV(center, radius * 0.92f, Fade(SKYBLUE, alpha * 0.75f));
    DrawCircleLinesV(center, radius * 0.62f, Fade(GOLD, alpha * 0.75f));
    DrawPolyLinesEx(center, 6, radius * 0.92f, timeSec * 5.0f, 1.5f, Fade(GOLD, alpha));
    DrawPolyLinesEx(center, 3, radius * 0.88f, -timeSec * 7.5f, 1.5f, Fade(SKYBLUE, alpha * 0.85f));
}

inline void drawAlchemyPanel(Rectangle r, Color accent = GOLD, Color fill = {17, 23, 34, 246}) {
    DrawRectangleRounded({r.x + 5, r.y + 7, r.width, r.height}, 0.04f, 8, Fade(BLACK, 0.55f));
    DrawRectangleRounded(r, 0.04f, 8, fill);
    DrawRectangleRoundedLinesEx(r, 0.04f, 8, 2.0f, accent);
    DrawRectangleRoundedLinesEx({r.x + 5, r.y + 5, r.width - 10, r.height - 10},
                                0.03f, 8, 1.0f, Fade(accent, 0.24f));

    const float inset = 11.0f;
    DrawCircleV({r.x + inset, r.y + inset}, 2.8f, accent);
    DrawCircleV({r.x + r.width - inset, r.y + inset}, 2.8f, accent);
    DrawCircleV({r.x + inset, r.y + r.height - inset}, 2.8f, accent);
    DrawCircleV({r.x + r.width - inset, r.y + r.height - inset}, 2.8f, accent);
}

inline bool drawButton(Rectangle r, const char* label, Color bg, Color hoverBg,
                       int fontSize = 20, bool enabled = true) {
    Vector2 mouse = mousePos();
    bool hovered = enabled && CheckCollisionPointRec(mouse, r);
    Color fill = !enabled ? Color{36, 40, 50, 255} : (hovered ? hoverBg : bg);
    Color border = !enabled ? Color{65, 70, 82, 255} : (hovered ? GOLD : Color{115, 125, 145, 255});

    DrawRectangleRounded({r.x + 2, r.y + 4, r.width, r.height}, 0.18f, 6, Fade(BLACK, 0.45f));
    DrawRectangleRounded(r, 0.18f, 6, fill);
    DrawRectangleRoundedLinesEx(r, 0.18f, 6, hovered ? 2.5f : 1.5f, border);

    if (hovered) {
        DrawCircleV({r.x + 8, r.y + 8}, 2.0f, GOLD);
        DrawCircleV({r.x + r.width - 8, r.y + 8}, 2.0f, GOLD);
    }

    float sz = static_cast<float>(fontSize) * 0.88f;
    float sp = std::max(1.0f, sz * 0.06f);
    Vector2 dims = MeasureTextEx(gameFont(), label, sz, sp);
    int tx = static_cast<int>(r.x + (r.width - dims.x) * 0.5f);
    int ty = static_cast<int>(r.y + (r.height - dims.y) * 0.5f);
    drawText(label, tx, ty, fontSize, enabled ? WHITE : GRAY);

    return hovered && IsMouseButtonPressed(MOUSE_LEFT_BUTTON);
}

inline void handleTextInput(std::string& buffer, size_t maxLen) {
    int key = GetCharPressed();
    while (key > 0) {
        if (key >= 32 && key <= 125 && buffer.size() < maxLen) {
            buffer.push_back(static_cast<char>(key));
        }
        key = GetCharPressed();
    }
    if (IsKeyPressed(KEY_BACKSPACE) && !buffer.empty()) {
        buffer.pop_back();
    }
}

inline const char* stampShortLabel(StampType st) {
    switch (st) {
        case StampType::GOLD_STAMP:  return "GOLD";
        case StampType::ECHO_STAMP:  return "ECHO";
        case StampType::PRISM_STAMP: return "PRISM";
        case StampType::WILD_STAMP:  return "WILD";
        case StampType::ZERO_STAMP:  return "ZERO";
        default:                     return "";
    }
}

inline Color stampBadgeColor(StampType st) {
    switch (st) {
        case StampType::GOLD_STAMP:  return GOLD;
        case StampType::ECHO_STAMP:  return SKYBLUE;
        case StampType::PRISM_STAMP: return MAGENTA;
        case StampType::WILD_STAMP:  return LIME;
        case StampType::ZERO_STAMP:  return ORANGE;
        default:                     return BLANK;
    }
}

inline uint64_t computeDailySeed() {
    std::time_t now = std::time(nullptr);
    std::tm tmNow = *std::localtime(&now);
    uint64_t yyyymmdd = static_cast<uint64_t>(tmNow.tm_year + 1900) * 10000ULL +
                        static_cast<uint64_t>(tmNow.tm_mon + 1) * 100ULL +
                        static_cast<uint64_t>(tmNow.tm_mday);
    return yyyymmdd * 1000003ULL;
}

struct TooltipData {
    bool active = false;
    std::string title;
    std::string subtitle;
    std::string body;
    Color accent = GOLD;
};

inline void drawCursorTooltip(const TooltipData& tip) {
    if (!tip.active) return;

    const float boxW = 315.0f;
    const int pad = 14;
    const int maxTextW = static_cast<int>(boxW) - pad * 2;

    std::vector<std::string> lines;
    std::string current;
    size_t start = 0;
    while (start < tip.body.size()) {
        size_t space = tip.body.find(' ', start);
        std::string word = (space == std::string::npos)
            ? tip.body.substr(start)
            : tip.body.substr(start, space - start);
        std::string candidate = current.empty() ? word : (current + " " + word);
        if (!current.empty() && measureText(candidate.c_str(), 15) > maxTextW) {
            lines.push_back(current);
            current = word;
        } else {
            current = candidate;
        }
        if (space == std::string::npos) break;
        start = space + 1;
    }
    if (!current.empty()) lines.push_back(current);

    float boxH = 56.0f + (tip.subtitle.empty() ? 0.0f : 20.0f) + lines.size() * 20.0f;
    Vector2 m = mousePos();
    float x = m.x + 18.0f;
    float y = m.y + 18.0f;
    if (x + boxW > VIRTUAL_W - 12.0f) x = m.x - boxW - 14.0f;
    if (y + boxH > VIRTUAL_H - 12.0f) y = VIRTUAL_H - boxH - 12.0f;
    if (x < 10.0f) x = 10.0f;
    if (y < 10.0f) y = 10.0f;

    drawAlchemyPanel({x, y, boxW, boxH}, tip.accent, {14, 19, 29, 250});

    int ty = static_cast<int>(y) + pad;
    drawText(tip.title.c_str(), static_cast<int>(x) + pad, ty, 18, tip.accent);
    ty += 24;

    if (!tip.subtitle.empty()) {
        drawText(tip.subtitle.c_str(), static_cast<int>(x) + pad, ty, 14, SKYBLUE);
        ty += 20;
    }

    for (const auto& ln : lines) {
        drawText(ln.c_str(), static_cast<int>(x) + pad, ty, 15, RAYWHITE);
        ty += 20;
    }
}

} // namespace ga::ui