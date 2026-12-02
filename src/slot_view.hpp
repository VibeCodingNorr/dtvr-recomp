// SPDX-License-Identifier: GPL-3.0-only
// The slot machine window SLOT (seg2:6426 / 6855) over the map: the housing
// bmp/slot<N>.bmp and the animation records of src/slot_records.hpp (lever, reels,
// sum display and the gears of three to five reels), played pass by pass from the
// lever pull. Cosmetic presentation: the result comes from the game (round 23).
#pragma once

#include "layout.hpp"
#include "sbs.hpp"
#include "dac_texture.hpp"
#include "sdl_assets.hpp"
#include "slot_records.hpp"
#include "slot_timing.hpp"

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace dtvr {

class SlotView {
public:
    // The DAC writes of the game (water cycle, season land) the pictures follow.
    void setDac(const DacColours* dac) { dac_ = dac; }
    SlotView(SDL_Renderer* renderer, const std::filesystem::path& root);
    // Starts the animation for a new spin (reel values 1..6, one to five reels).
    // Automatic: the window slides out by itself after the count (seg2:664E); Keys: it
    // waits for key(); Follow (recomp): for the events of a player at another machine.
    void start(const std::vector<int>& reels, Uint32 now, SlotTiming::Mode mode);
    // Enter / Space (seg2:6B4A, for every player): 1 the lever is pulled (seg2:6A09),
    // 3 the turning reels end their turn (seg2:6AA2; both play sound 2 on channel 1),
    // 2 after the count the window slides out (seg2:6B08); 0 when unused.
    int key(Uint32 now) { return timing_.key(now); }
    // seg2:69AD: Escape / Backspace (and the right button) close the window in state 1
    // or 2 (DS:A780 <= 2: before the lever, or turning without a stop key). The game
    // decides whether the spin may be taken back (Würfeln of a human).
    bool cancellable(Uint32 now) const { return timing_.cancellable(now); }
    void close() { timing_.close(); } // DestroyWindow at once, no slide (seg2:69F6)
    bool active(Uint32 now) const { return timing_.active(now); }
    // The lever's callback seg2:7671 has set the reels turning.
    bool running(Uint32 now) const { return timing_.running(now); }
    // The last reel has stopped and the sum is shown (state 4, seg2:7EAC).
    bool stopped(Uint32 now) const { return timing_.stopped(now); }
    // RECOMP (network game): the timing with this window's events and a follower's.
    SlotTiming& timing() { return timing_; }
    const SlotTiming& timing() const { return timing_; }
    // Draws the window horizontally centred in the map window: created at y = -height
    // (seg2:6528), slid down 16 x 16 pixels (seg2:6717) before the reels run and up
    // again at the end (seg2:67B8), one step per 20 ms (seg6:0CDF(20)).
    void draw(const ScreenRect& map, Uint32 now);

    static constexpr Uint32 kTickMs = SlotTiming::kTickMs;
    static constexpr Uint32 kNever = SlotTiming::kNever;

private:
    SDL_Texture* frame(int reels, const std::string& name);
    SDL_Texture* housing(int reels);
    void loadFrames(const std::filesystem::path& relative); // into pixels_ / sizes_

    SDL_Renderer* renderer_;
    std::filesystem::path root_;
    std::map<std::string, std::vector<uint8_t>> pixels_;   // slot0 / slot3-5.sbs frames (upper-case names)
    std::map<std::string, std::pair<int, int>> sizes_;
    std::map<std::string, DacTexture> textures_;            // per housing palette; SLTHAD hold water
    const DacColours* dac_ = nullptr;
    // Read once (round perf-stutter): the parsed .sbs files and the housings' palettes,
    // which every spin and every new frame texture read from disk before.
    std::map<std::string, SbsFile> files_;
    std::map<int, Surface> palettes_;
    const SDL_Surface* housingPalette(int reels);
    SlotTiming timing_;
};

} // namespace dtvr
