// SPDX-License-Identifier: GPL-3.0-only
// Road obstacles on the map of the game window: rally.exe writes the obstacle's tile
// into europe.map (seg6:273B) when it is placed — the puddle 0x836 of Regen, the snow
// 0x20F, the rocks 0x826, the nails 0x20E — and writes the saved cell back when it
// expires or is cleared (seg8:62FB -> 6358). Evidence in docs/formats.md "Road
// obstacles and property damage".
#include "game_screen.hpp"

namespace dtvr {

void GameScreen::redrawCell(int x, int y, bool views) {
    if (!world_ || !ambientMap_ || x < 0 || y < 0 || x >= WorldMap::kSize || y >= WorldMap::kSize) return;
    if (SDL_LockSurface(world_.get()) != 0) return;
    auto* pixels = static_cast<uint8_t*>(world_->pixels);
    renderCell(*ambientMap_, tiles_, views, x, y,
               pixels + size_t(y) * WorldMap::kTile * size_t(world_->pitch) + size_t(x) * WorldMap::kTile,
               world_->pitch);
    SDL_UnlockSurface(world_.get());
}

void GameScreen::syncObstacleTiles(bool views) {
    if (!ambientMap_) return;
    const auto& slots = game_.obstacles().slots();
    auto wanted = [&](size_t i) {
        ShownObstacle w;
        const ObstacleTile t = obstacleTile(slots[i].type);
        if (t.layer < 0) return w;
        w.active = true;
        w.x = slots[i].x;
        w.y = slots[i].y;
        w.layer = t.layer;
        w.tile = t.tile;
        return w;
    };
    auto same = [](const ShownObstacle& a, const ShownObstacle& b) {
        return a.active == b.active && (!a.active || (a.x == b.x && a.y == b.y && a.layer == b.layer && a.tile == b.tile));
    };
    // First give the cells of removed or moved entries their saved values back (seg8:6358),
    // then write the new ones (seg8:67F8 saves the cell first, +0xC, seg8:68D3).
    for (size_t i = 0; i < obstacleTiles_.size(); ++i) {
        ShownObstacle& s = obstacleTiles_[i];
        if (!s.active || same(s, wanted(i))) continue;
        ambientMap_->setTile(s.layer, s.x, s.y, s.saved);
        redrawCell(s.x, s.y, views);
        s.active = false;
    }
    for (size_t i = 0; i < obstacleTiles_.size(); ++i) {
        ShownObstacle& s = obstacleTiles_[i];
        const ShownObstacle w = wanted(i);
        if (s.active || !w.active) continue;
        // The event's scene runs first; rain and snow wait for their message as well (the
        // place's message keeps the view on it, GameScreen::eventFocus).
        if (eventSceneActive(sceneNow()) || (obstacleTile(slots[i].type).afterMessage && focus_.active)) continue;
        s = w;
        s.saved = uint16_t(ambientMap_->cell(w.layer, w.x, w.y) & WorldMap::kTileMask);
        ambientMap_->setTile(w.layer, w.x, w.y, w.tile);
        redrawCell(w.x, w.y, views);
    }
}

} // namespace dtvr
