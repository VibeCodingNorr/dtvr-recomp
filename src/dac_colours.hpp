// SPDX-License-Identifier: GPL-3.0-only
// The VGA DAC entries rally.exe writes past the palette manager (seg5:2FB4): the
// water cycle 0x90..0x99 (seg5:3BB9) and the season land colours 0x33..0x38
// (seg5:3CB6). Every window blits its WinG DIB with the identity palette DS:A130
// (seg5:3941, WinGSetDIBColorTable(…, 0x90, 10, DS:9CA2) before each map blit), so
// these entries recolour every pixel of those indices on the screen, sprites and
// window pictures included. No SDL. Evidence in docs/formats.md "Colour cycling".
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace dtvr {

struct DacColours {
    struct Rgb { uint8_t r = 0, g = 0, b = 0; };
    static constexpr int kGroundFirst = 0x33, kGroundCount = 6; // seg5:3DF0 / 3DEE
    static constexpr int kWaterFirst = 0x90, kWaterCount = 10;  // seg5:3C40 / 3C3E

    static bool affected(int index) {
        return (index >= kGroundFirst && index < kGroundFirst + kGroundCount)
            || (index >= kWaterFirst && index < kWaterFirst + kWaterCount);
    }
    // Whether a picture holds a pixel the DAC writes change.
    static bool affects(const uint8_t* pixels, size_t count) {
        for (size_t i = 0; i < count; ++i)
            if (affected(pixels[i])) return true;
        return false;
    }

    // The entries as last written; `serial` grows with every change, so a picture
    // knows when to take the colours again. Without a write (title, before the first
    // map) a picture keeps its file's colours.
    void setGround(const std::array<Rgb, kGroundCount>& colours) { set(ground_, groundSet_, colours); }
    void setWater(const std::array<Rgb, kWaterCount>& colours) { set(water_, waterSet_, colours); }
    void clear() {
        if (!groundSet_ && !waterSet_) return;
        groundSet_ = waterSet_ = false;
        ++serial_;
    }
    uint32_t serial() const { return serial_; }

    // The colour the DAC shows for `index`, or false when no write covers it.
    bool colour(int index, Rgb& out) const {
        if (groundSet_ && index >= kGroundFirst && index < kGroundFirst + kGroundCount) {
            out = ground_[size_t(index - kGroundFirst)];
            return true;
        }
        if (waterSet_ && index >= kWaterFirst && index < kWaterFirst + kWaterCount) {
            out = water_[size_t(index - kWaterFirst)];
            return true;
        }
        return false;
    }

private:
    template <size_t N>
    void set(std::array<Rgb, N>& into, bool& isSet, const std::array<Rgb, N>& colours) {
        bool same = isSet;
        for (size_t i = 0; same && i < N; ++i)
            same = into[i].r == colours[i].r && into[i].g == colours[i].g && into[i].b == colours[i].b;
        if (same) return;
        into = colours;
        isSet = true;
        ++serial_;
    }

    std::array<Rgb, kGroundCount> ground_{};
    std::array<Rgb, kWaterCount> water_{};
    bool groundSet_ = false, waterSet_ = false;
    uint32_t serial_ = 1;
};

} // namespace dtvr
