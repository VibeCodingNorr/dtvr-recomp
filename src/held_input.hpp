// SPDX-License-Identifier: GPL-3.0-only
// Input held back while rally.exe runs a loop without a message pump (no SDL).
//
// The CHANCE blink of the Risiko window (seg7:6A76-6ABB) waits with seg6:0CDF, a busy
// TimerCount loop (seg6:0D25), and repaints with InvalidateRect / UpdateWindow only; no
// PeekMessage runs, so keys and clicks of those 2.4 s stay queued. The next pump takes
// them in their order: for a further level the first wait's seg6:03F7 (seg7:68A8), after a
// dark press or the win the message window's modal loop (seg6:0FB4) with text 41002 / 41003.
// HeldInput queues input while held (and behind input still queued, keeping the order)
// and hands it out once the hold has ended.
#pragma once

#include <utility>
#include <vector>

namespace dtvr {

template <class Event>
class HeldInput {
public:
    void hold(bool held) { held_ = held; }
    bool held() const { return held_; }
    bool waiting() const { return held_ || !queue_.empty(); } // offer() would queue
    // True: the event is queued (held, or older input still waits); false: handle it now.
    bool offer(const Event& event) {
        if (!held_ && queue_.empty()) return false;
        queue_.push_back(event);
        return true;
    }
    // The queued input in its order once the hold has ended (the next pump), else nothing.
    std::vector<Event> release() {
        if (held_) return {};
        return std::exchange(queue_, {});
    }

private:
    bool held_ = false;
    std::vector<Event> queue_;
};

} // namespace dtvr
