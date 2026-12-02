// SPDX-License-Identifier: GPL-3.0-only
#include "slot_view.hpp"

#include "sbs.hpp"

#include <algorithm>
#include <cctype>

namespace fs = std::filesystem;

namespace dtvr {
namespace {

std::string upper(std::string s) {
    for (char& c : s) c = char(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

} // namespace

SlotView::SlotView(SDL_Renderer* renderer, const fs::path& root) : renderer_(renderer), root_(root) {
    loadFrames("sbs/slot0.sbs"); // loaded at start (DS:02B1)
}

void SlotView::loadFrames(const fs::path& relative) {
    const std::string key = relative.generic_string();
    auto it = files_.find(key);
    if (it == files_.end()) {
        const fs::path file = findCaseInsensitive(root_, relative);
        if (file.empty()) return;
        it = files_.emplace(key, parseSbs(readFile(file))).first;
    }
    for (const SbsFrame& f : it->second.frames) {
        pixels_[upper(f.name)] = f.pixels;
        sizes_[upper(f.name)] = {f.width, f.height};
    }
}

SDL_Texture* SlotView::housing(int reels) {
    const std::string key = "housing" + std::to_string(reels);
    if (auto it = textures_.find(key); it != textures_.end()) return it->second.get(dac_ ? *dac_ : DacColours{});
    DacTexture t;
    const fs::path path = findCaseInsensitive(root_, "bmp/slot" + std::to_string(reels) + ".bmp");
    if (!path.empty()) t = DacTexture(renderer_, loadBmp(path));
    return textures_.emplace(key, std::move(t)).first->second.get(dac_ ? *dac_ : DacColours{});
}

const SDL_Surface* SlotView::housingPalette(int reels) {
    auto it = palettes_.find(reels);
    if (it == palettes_.end()) {
        Surface surface(nullptr, SDL_FreeSurface);
        const fs::path path = findCaseInsensitive(root_, "bmp/slot" + std::to_string(reels) + ".bmp");
        if (!path.empty()) surface = loadBmp(path);
        it = palettes_.emplace(reels, std::move(surface)).first;
    }
    return it->second.get();
}

SDL_Texture* SlotView::frame(int reels, const std::string& name) {
    // Frames are drawn into the housing DIB, so they use the housing's palette
    // (seg2:6C63 sets colours 10..153 from it).
    const std::string key = std::to_string(reels) + ":" + upper(name);
    if (auto it = textures_.find(key); it != textures_.end()) return it->second.get(dac_ ? *dac_ : DacColours{});
    DacTexture t;
    const auto px = pixels_.find(upper(name));
    const SDL_Surface* palette = px != pixels_.end() ? housingPalette(reels) : nullptr;
    if (palette) {
        const auto [w, h] = sizes_[upper(name)];
        Surface s(SDL_CreateRGBSurfaceWithFormat(0, w, h, 8, SDL_PIXELFORMAT_INDEX8), SDL_FreeSurface);
        if (s && palette->format->palette) {
            SDL_SetSurfacePalette(s.get(), palette->format->palette);
            for (int y = 0; y < h; ++y)
                std::copy_n(&px->second[size_t(y) * size_t(w)], w, static_cast<uint8_t*>(s->pixels) + y * s->pitch);
            // No colour key: the records have +0xD = 0, so seg6:41A2 copies them opaque
            // (seg2:913A), index 0 included (count_<d> has 58 such pixels).
            t = DacTexture(renderer_, std::move(s));
        }
    }
    return textures_.emplace(key, std::move(t)).first->second.get(dac_ ? *dac_ : DacColours{});
}

void SlotView::start(const std::vector<int>& reels, Uint32 now, SlotTiming::Mode mode) {
    timing_.start(reels, now, mode);
    // seg2:6426: "sbs\\slot%i.sbs" (DS:2E8E) with the gear frames; only slot3-5 exist.
    if (timing_.reels().size() >= 3) loadFrames("sbs/slot" + std::to_string(timing_.reels().size()) + ".sbs");
}

void SlotView::draw(const ScreenRect& map, Uint32 now) {
    if (!active(now)) return;
    const int n = int(timing_.reels().size());
    SDL_Texture* box = housing(n);
    if (!box) return;
    int w = 0, h = 0;
    SDL_QueryTexture(box, nullptr, nullptr, &w, &h);
    const int x0 = map.x + map.w / 2 - w / 2, y0 = map.y - h + timing_.slideOffset(now); // seg2:6528 / 6717
    const SDL_Rect target{x0, y0, w, h};
    const SDL_Rect clip{map.x, map.y, map.w, map.h}; // a child of the map window
    SDL_RenderSetClipRect(renderer_, &clip);
    SDL_RenderCopy(renderer_, box, nullptr, &target);
    auto blit = [&](const std::string& name, int x, int y) {
        if (SDL_Texture* t = frame(n, name)) {
            int fw = 0, fh = 0;
            SDL_QueryTexture(t, nullptr, nullptr, &fw, &fh);
            const SDL_Rect r{x0 + x, y0 + y, fw, fh};
            SDL_RenderCopy(renderer_, t, nullptr, &r);
        }
    };
    // The records from the lever pull to this pass (seg2:6DCB), drawn into the housing.
    if (timing_.leverPulled(now)) {
        SlotRecords records(timing_.reels());
        timing_.play(records, timing_.passAt(now));
        for (const SlotFrame& f : records.frames()) blit(f.name, f.x, f.y);
    }
    SDL_RenderSetClipRect(renderer_, nullptr);
}

} // namespace dtvr
