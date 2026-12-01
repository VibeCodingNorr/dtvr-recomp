// SPDX-License-Identifier: GPL-3.0-only
// The busy cursor of the running OS while the game loads. rally.exe sets the Windows
// 3.1 hourglass (IDC_WAIT, seg5:001B) and restores the old cursor at seg5:0207; the
// rebuild shows the system's own wait cursor over the same span (user decision
// 2026-11-25) instead of imitating the hourglass. Without a system cursor (SDL's dummy
// video driver) nothing changes.
#pragma once

#include <SDL.h>

namespace dtvr {

class BusyCursor {
public:
    BusyCursor() {
        cursor_ = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_WAIT); // NULL: not supported, ignore
        if (!cursor_) return;
        previous_ = SDL_GetCursor();
        SDL_SetCursor(cursor_);
        active_ = true;
    }
    BusyCursor(const BusyCursor&) = delete;
    BusyCursor& operator=(const BusyCursor&) = delete;
    ~BusyCursor() {
        release();
        if (cursor_) SDL_FreeCursor(cursor_);
    }
    // Back to the cursor from before (seg5:0207); a second call does nothing.
    void release() {
        if (!active_) return;
        active_ = false;
        SDL_SetCursor(previous_ ? previous_ : SDL_GetDefaultCursor());
    }

private:
    SDL_Cursor* cursor_ = nullptr;
    SDL_Cursor* previous_ = nullptr; // owned by SDL
    bool active_ = false;
};

// The wait cursor rally.exe sets around its other file loads (LoadCursor(IDC_WAIT) and
// SetCursor, the old cursor back at the end): the whole-file loader seg6:027F (seg6:0297:
// the data files, the season tiles of seg5:186A, the SBS files of seg6:3E38, the sights),
// the season colours seg5:3CB6 (3E1C), the sound effects seg1:2E69 (3030), the WAV loader
// around seg1:31F6, the ambient map objects seg8:7CFB (7D14) and the shut-down seg5:23A5
// (23C2). The rebuild shows the system's wait cursor (user decision 2026-11-25) for the
// span of the same loads; scopes nest, the outermost one restores the cursor from before.
// Without a system cursor (SDL's dummy driver) nothing changes.
class WaitCursorScope {
public:
    WaitCursorScope() {
        if (depth()++ > 0) return;
        if (!cursor()) cursor() = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_WAIT);
        if (!cursor()) return;
        previous() = SDL_GetCursor();
        SDL_SetCursor(cursor());
    }
    WaitCursorScope(const WaitCursorScope&) = delete;
    WaitCursorScope& operator=(const WaitCursorScope&) = delete;
    ~WaitCursorScope() {
        if (--depth() > 0 || !cursor()) return;
        SDL_SetCursor(previous() ? previous() : SDL_GetDefaultCursor());
    }
    static int nesting() { return depth(); }

private:
    static int& depth() { static int d = 0; return d; }
    static SDL_Cursor*& cursor() { static SDL_Cursor* c = nullptr; return c; } // kept for the process
    static SDL_Cursor*& previous() { static SDL_Cursor* p = nullptr; return p; } // owned by SDL
};

} // namespace dtvr
