#pragma once
#include "raylib.h"
#include <string>
#include <unordered_map>
#include <vector>

namespace ga {

class VfxManager {
public:
    VfxManager() = default;
    ~VfxManager();

    VfxManager(const VfxManager&) = delete;
    VfxManager& operator=(const VfxManager&) = delete;

    // Loads <dir>/<key>.png + <dir>/<key>.json
    void loadAllFromDir(const std::string& dir = "assets/vfx");
    bool loadEffect(const std::string& key, const std::string& pngPath, const std::string& jsonPath);

    // Spawn a sprite-sheet effect centered on its pixelfx pivot
    void spawn(const std::string& key, Vector2 pos, float scale = 1.6f, Color tint = WHITE);

    // Spawn floating combat/score text (e.g. "+1,920", "ALCHEMY 15!")
    void spawnFloatingText(const std::string& text, Vector2 pos, Color color,
                           int fontSize = 24, float duration = 1.1f);

    // Trigger screen shake (pixels)
    void addShake(float intensity);

    void update(float dt);
    void draw() const;

    // Apply via BeginMode2D or add directly to UI offsets
    Vector2 shakeOffset() const { return currentShakeOffset_; }

private:
    struct SheetAsset {
        Texture2D texture{};
        int frameW = 0;
        int frameH = 0;
        int columns = 1;
        int totalFrames = 1;
        float fps = 24.0f;
        int pivotX = 0;
        int pivotY = 0;
        bool loop = false;
    };

    struct ActiveFx {
        std::string key;
        Vector2 pos{};
        float scale = 1.0f;
        Color tint = WHITE;
        float elapsed = 0.0f;
    };

    struct FloatingText {
        std::string text;
        Vector2 pos{};
        Color color = WHITE;
        int fontSize = 22;
        float elapsed = 0.0f;
        float duration = 1.0f;
    };

    std::unordered_map<std::string, SheetAsset> assets_;
    std::vector<ActiveFx> activeFx_;
    std::vector<FloatingText> texts_;

    float shakeIntensity_ = 0.0f;
    Vector2 currentShakeOffset_{0.0f, 0.0f};
};

} // namespace ga