// SPDX-License-Identifier: GPL-3.0-only
#include "balance_follow.hpp"

namespace dtvr {

bool BalanceProgress::clickBefore(int32_t pass) const {
    bool v = false;
    return clicks.answer(pass, v) && v;
}

bool BalanceProgress::escapeBefore(int32_t pass) const {
    bool v = false;
    return escapes.answer(pass, v) && v;
}

bool BalanceProgress::endBefore(int32_t pass) const {
    bool v = false;
    return ends.answer(pass, v) && v;
}

bool BalanceFollowIo::voicePlaying() {
    bool v = false;
    if (!host_ || !host_->voice.answer(own_.voice.calls, v)) v = device_.voicePlaying();
    own_.voice.record(v);
    return v;
}

bool BalanceFollowIo::talking() {
    bool v = false;
    if (!host_ || !host_->talk.answer(own_.talk.calls, v)) v = device_.talking();
    own_.talk.record(v);
    return v;
}

} // namespace dtvr
