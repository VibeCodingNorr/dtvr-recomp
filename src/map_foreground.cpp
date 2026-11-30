// SPDX-License-Identifier: GPL-3.0-only
#include "map_foreground.hpp"

#include <algorithm>
#include <array>

namespace dtvr {

void ForegroundLayer::build(SDL_Renderer* renderer, const WorldMap& map, const std::vector<Tile>& tiles, bool views,
                            const SDL_Palette& palette, const SDL_Rect& source) {
    constexpr int T = WorldMap::kTile;
    source_ = source;
    any_ = false;
    if (source.w <= 0 || source.h <= 0) return;
    if (!indexed_ || indexed_->w != source.w || indexed_->h != source.h) {
        indexed_.reset(SDL_CreateRGBSurfaceWithFormat(0, source.w, source.h, 8, SDL_PIXELFORMAT_INDEX8));
        rgb_.reset(SDL_CreateRGBSurfaceWithFormat(0, source.w, source.h, 32, SDL_PIXELFORMAT_ARGB8888));
        texture_.reset(renderer ? SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
                                                    source.w, source.h)
                                : nullptr);
        if (texture_) SDL_SetTextureBlendMode(texture_.get(), SDL_BLENDMODE_BLEND);
    }
    if (!indexed_ || !rgb_ || !texture_) return;
    SDL_SetPaletteColors(indexed_->format->palette, palette.colors, 0, std::min(palette.ncolors, 256));
    SDL_FillRect(indexed_.get(), nullptr, 0);
    std::array<uint8_t, T * T> cell{};
    auto* pixels = static_cast<uint8_t*>(indexed_->pixels);
    const int x0 = source.x / T, y0 = source.y / T;
    const int x1 = (source.x + source.w - 1) / T, y1 = (source.y + source.h - 1) / T;
    for (int cy = y0; cy <= y1; ++cy)
        for (int cx = x0; cx <= x1; ++cx) {
            if (!drawsForeground(map.cell(1, cx, cy), views, tiles.size())) continue;
            cell.fill(0);
            renderForegroundCell(map, tiles, views, cx, cy, cell.data(), T);
            for (int py = 0; py < T; ++py) {
                const int y = cy * T + py - source.y;
                if (y < 0 || y >= source.h) continue;
                for (int px = 0; px < T; ++px) {
                    const int x = cx * T + px - source.x;
                    if (x < 0 || x >= source.w || !cell[size_t(py * T + px)]) continue;
                    pixels[size_t(y) * size_t(indexed_->pitch) + size_t(x)] = cell[size_t(py * T + px)];
                }
            }
            any_ = true;
        }
    if (!any_) return;
    SDL_FillRect(rgb_.get(), nullptr, 0); // transparent
    SDL_SetColorKey(indexed_.get(), SDL_TRUE, 0); // colour key 0 as seg6:2C0A's blit
    SDL_SetSurfaceBlendMode(indexed_.get(), SDL_BLENDMODE_NONE);
    SDL_BlitSurface(indexed_.get(), nullptr, rgb_.get(), nullptr);
    SDL_UpdateTexture(texture_.get(), nullptr, rgb_->pixels, rgb_->pitch);
}

void ForegroundLayer::overlay(SDL_Renderer* renderer, const SDL_Rect& drawn, const SDL_Rect& target, int z) const {
    if (!any_ || !texture_ || drawn.w <= 0 || drawn.h <= 0) return;
    constexpr int T = WorldMap::kTile;
    const CellSpan cells = coveredCells(drawn.x, drawn.y, drawn.w, drawn.h);
    const SDL_Rect covered{cells.x * T, cells.y * T, cells.columns * T, cells.rows * T};
    SDL_Rect part;
    if (!SDL_IntersectRect(&covered, &source_, &part)) return;
    const SDL_Rect from{part.x - source_.x, part.y - source_.y, part.w, part.h};
    const SDL_Rect to{target.x + from.x * z, target.y + from.y * z, part.w * z, part.h * z};
    SDL_RenderCopy(renderer, texture_.get(), &from, &to);
}

} // namespace dtvr
