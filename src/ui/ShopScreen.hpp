#pragma once
#include "core/GameSession.hpp"
#include "db/DatabaseManager.hpp"
#include "ui/CardAtlas.hpp"
#include "ui/SoundEffects.hpp"
#include "ui/VfxManager.hpp"
#include <string>
#include <vector>

namespace ga {

enum class ShopResult {
    STAY,
    NEXT_ROUND
};

class ShopScreen {
public:
    void enterShop(const GameSession& session, const CatalogBundle& catalogs);
    ShopResult updateAndDraw(GameSession& session, DatabaseManager& db,
                               const CatalogBundle& catalogs, const CardAtlas& atlas,
                               bool fourColorMode,
                               VfxManager* vfx = nullptr,
                               SoundEffects* sfx = nullptr);

private:
    enum class DeckPickMode { NONE, STAMP, BURN, MIRROR };

    std::vector<ShopOffering> offerings_;
    int rerollCount_ = 0;
    std::string statusBanner_;
    bool statusIsError_ = false;

    DeckPickMode pickMode_ = DeckPickMode::NONE;
    int pendingOfferingIndex_ = -1;
};

} // namespace ga