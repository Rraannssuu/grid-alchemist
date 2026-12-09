#include "ui/VfxManager.hpp"
#include "ui/UiHelpers.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <sstream>

namespace ga {

namespace {

bool findIntAfterKey(const std::string& json, const std::string& key, int& outVal) {
    auto pos = json.find("\"" + key + "\"");
    if (pos == std::string::npos) return false;
    pos = json.find(':', pos);
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
    if (pos >= json.size()) return false;
    outVal = std::atoi(json.c_str() + pos);
    return true;
}

bool findFloatAfterKey(const std::string& json, const std::string& key, float& outVal) {
    auto pos = json.find("\"" + key + "\"");
    if (pos == std::string::npos) return false;
    pos = json.find(':', pos);
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
    if (pos >= json.size()) return false;
    outVal = std::strtof(json.c_str() + pos, nullptr);
    return true;
}

bool findBoolAfterKey(const std::string& json, const std::string& key, bool& outVal) {
    auto pos = json.find("\"" + key + "\"");
    if (pos == std::string::npos) return false;
    pos = json.find(':', pos);
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
    if (json.compare(pos, 4, "true") == 0) { outVal = true; return true; }
    if (json.compare(pos, 5, "false") == 0) { outVal = false; return true; }
    return false;
}

bool findIntPairAfterKey(const std::string& json, const std::string& key, int& outA, int& outB) {
    auto pos = json.find("\"" + key + "\"");
    if (pos == std::string::npos) return false;
    pos = json.find('[', pos);
    if (pos == std::string::npos) return false;
    ++pos;
    outA = std::atoi(json.c_str() + pos);
    auto comma = json.find(',', pos);
    if (comma == std::string::npos) return false;
    outB = std::atoi(json.c_str() + comma + 1);
    return true;
}

} // namespace

VfxManager::~VfxManager() {
    for (auto& [k, asset] : assets_) {
        if (asset.texture.id != 0) UnloadTexture(asset.texture);
    }
    assets_.clear();
}

void VfxManager::loadAllFromDir(const std::string& dir) {
    static const char* keys[] = {
        "blink_in", "mana_burst", "magic_circle", "frost_nova",
        "coin_collect", "spawn_portal", "confetti"
    };
    for (const char* k : keys) {
        loadEffect(k, dir + "/" + k + ".png", dir + "/" + k + ".json");
    }
}

bool VfxManager::loadEffect(const std::string& key, const std::string& pngPath, const std::string& jsonPath) {
    if (!FileExists(pngPath.c_str()) || !FileExists(jsonPath.c_str())) {
        return false;
    }

    std::ifstream ifs(jsonPath);
    if (!ifs) return false;
    std::ostringstream ss;
    ss << ifs.rdbuf();
    std::string json = ss.str();

    // Parse meta.pixelfx block if present
    auto metaPos = json.find("\"pixelfx\"");
    std::string metaSub = (metaPos != std::string::npos) ? json.substr(metaPos) : json;

    SheetAsset asset;
    asset.texture = LoadTexture(pngPath.c_str());
    if (asset.texture.id == 0) return false;
    SetTextureFilter(asset.texture, TEXTURE_FILTER_POINT);

    findFloatAfterKey(metaSub, "fps", asset.fps);
    findBoolAfterKey(metaSub, "loop", asset.loop);
    findIntAfterKey(metaSub, "frames", asset.totalFrames);
    findIntAfterKey(metaSub, "columns", asset.columns);
    findIntPairAfterKey(metaSub, "frameSize", asset.frameW, asset.frameH);
    if (!findIntPairAfterKey(metaSub, "pivot", asset.pivotX, asset.pivotY)) {
        asset.pivotX = asset.frameW / 2;
        asset.pivotY = asset.frameH / 2;
    }

    if (asset.frameW <= 0 || asset.frameH <= 0 || asset.columns <= 0) {
        UnloadTexture(asset.texture);
        return false;
    }
    if (asset.fps <= 0.0f) asset.fps = 24.0f;

    auto it = assets_.find(key);
    if (it != assets_.end() && it->second.texture.id != 0) {
        UnloadTexture(it->second.texture);
    }
    assets_[key] = asset;
    return true;
}

void VfxManager::spawn(const std::string& key, Vector2 pos, float scale, Color tint) {
    if (assets_.find(key) == assets_.end()) return;
    activeFx_.push_back({key, pos, scale, tint, 0.0f});
}

void VfxManager::spawnFloatingText(const std::string& text, Vector2 pos, Color color,
                                   int fontSize, float duration) {
    texts_.push_back({text, pos, color, fontSize, 0.0f, duration});
}

void VfxManager::addShake(float intensity) {
    shakeIntensity_ = std::max(shakeIntensity_, intensity);
}

void VfxManager::update(float dt) {
    for (auto& fx : activeFx_) {
        fx.elapsed += dt;
    }
    activeFx_.erase(
        std::remove_if(activeFx_.begin(), activeFx_.end(), [&](const ActiveFx& fx) {
            const auto& a = assets_.at(fx.key);
            if (a.loop) return false;
            int frameIdx = static_cast<int>(fx.elapsed * a.fps);
            return frameIdx >= a.totalFrames;
        }),
        activeFx_.end()
    );

    for (auto& t : texts_) {
        t.elapsed += dt;
        t.pos.y -= 42.0f * dt;
    }
    texts_.erase(
        std::remove_if(texts_.begin(), texts_.end(),
                       [](const FloatingText& t) { return t.elapsed >= t.duration; }),
        texts_.end()
    );

    if (shakeIntensity_ > 0.1f) {
        int amp = static_cast<int>(std::ceil(shakeIntensity_));
        currentShakeOffset_.x = static_cast<float>(GetRandomValue(-amp, amp));
        currentShakeOffset_.y = static_cast<float>(GetRandomValue(-amp, amp));
        shakeIntensity_ *= std::pow(0.02f, dt); // smooth fast decay
    } else {
        shakeIntensity_ = 0.0f;
        currentShakeOffset_ = {0.0f, 0.0f};
    }
}

void VfxManager::draw() const {
    for (const auto& fx : activeFx_) {
        auto it = assets_.find(fx.key);
        if (it == assets_.end()) continue;
        const auto& a = it->second;

        int frameIdx = static_cast<int>(fx.elapsed * a.fps);
        if (a.loop) frameIdx %= a.totalFrames;
        else frameIdx = std::min(frameIdx, a.totalFrames - 1);

        int col = frameIdx % a.columns;
        int row = frameIdx / a.columns;

        Rectangle src{
            static_cast<float>(col * a.frameW),
            static_cast<float>(row * a.frameH),
            static_cast<float>(a.frameW),
            static_cast<float>(a.frameH)
        };

        float dstW = a.frameW * fx.scale;
        float dstH = a.frameH * fx.scale;
        Rectangle dst{
            fx.pos.x - a.pivotX * fx.scale,
            fx.pos.y - a.pivotY * fx.scale,
            dstW,
            dstH
        };

        DrawTexturePro(a.texture, src, dst, {0.0f, 0.0f}, 0.0f, fx.tint);
    }

    for (const auto& t : texts_) {
        float alpha = std::clamp(1.0f - (t.elapsed / t.duration), 0.0f, 1.0f);
        Color col = Fade(t.color, alpha);
        Color shadow = Fade(BLACK, alpha * 0.85f);
        int tw = ga::ui::measureText(t.text.c_str(), t.fontSize);
        int x = static_cast<int>(t.pos.x - tw * 0.5f);
        int y = static_cast<int>(t.pos.y);
        ga::ui::drawText(t.text.c_str(), x + 2, y + 2, t.fontSize, shadow);
        ga::ui::drawText(t.text.c_str(), x, y, t.fontSize, col);
    }
}

} // namespace ga