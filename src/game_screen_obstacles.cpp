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
        // The event's scene runs first. Rain and snow write their tile only once their
        // message has been closed: Regen seg8:42B0 flies the cloud (4628-4713) and rains
        // (seg8:6E0F at 47B4 / 485A), shows the message (seg6:51EA at 488E), then saves the
        // cell (seg8:67F8 at 48C8), writes the puddle 0x836 (seg6:273B at 48EC) and redraws
        // the cell (seg2:3305 at 4900 -> seg6:26B6); Schnee seg8:535E the same (6E0F 58C6 /
        // 596C, 51EA 59A0, 67F8 59DA, 273B(0x20F) 59FE, 3305 5A12). So the tile is held
        // while that message waits anywhere: still in the game, behind other messages or
        // open (with its scene first).
        // Steinschlag seg8:5A76 runs its scene (seg8:6E0F at 5DD1), then 67F8 / 273B(0x826) /
        // 3305 (5E50 / 5E72 / 5E86) before its message (seg6:51EA at 5EBA); the Nägel card
        // writes 0x20E at once (seg3:2175, 3305 at 2187).
        const Notice* front = messages_.front();
        const bool open = front && front->focusX == w.x && front->focusY == w.y;
        if (obstacleTileHeld(obstacleTile(slots[i].type), eventSceneActive(sceneNow()),
                             game_.hasNoticeAt(w.x, w.y) || messages_.waitsAt(w.x, w.y), open))
            continue;
        s = w;
        s.saved = uint16_t(ambientMap_->cell(w.layer, w.x, w.y) & WorldMap::kTileMask);
        ambientMap_->setTile(w.layer, w.x, w.y, w.tile);
        redrawCell(w.x, w.y, views);
    }
}

void GameScreen::syncEastTiles(bool views) {
    // seg8:69F0(0), the opening of the East: music, the border tiles (seg8:6A18-6BF8), the
    // map redrawn (seg6:29FC / 2BD9 at 6C03 / 6C08), then the message 5001 + random(2)
    // (seg6:51EA at 6C39). The loader calls it as well (seg8:AF72), so a loaded game with
    // the East open shows them at once, as the window's fresh map after a season change.
    // Held while its message still waits behind earlier ones (they are modal in rally.exe).
    if (eastShown_ || !ambientMap_ || !game_.eastOpen()) return;
    if (game_.hasNoticeText(5001, 5003) || messages_.waitsText(5001, 5003)) return;
    eastShown_ = true;
    for (const OpenedCell& c : openEastBarriers(*ambientMap_)) redrawCell(c.x, c.y, views);
}

} // namespace dtvr
