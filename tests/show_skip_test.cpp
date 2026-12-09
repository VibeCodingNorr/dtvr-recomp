// SPDX-License-Identifier: GPL-3.0-only
// Tests of the input owner's skip of a show in a network game (src/show_skip.hpp, protocol
// 30): the ShowSkip input through the codec, its malformed forms refused, and the host's
// rule that takes it only for the show still running there.
#include "protocol.hpp"

#include <cstdio>
#include <string>
#include <vector>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

namespace {

bool decodes(const InputMessage& m, InputMessage& back) {
    const std::vector<uint8_t> frame = ProtocolCodec::encode(m);
    const Board board;
    const std::vector<Town> towns;
    Message out;
    std::string error;
    if (!ProtocolCodec::decode(std::vector<uint8_t>(frame.begin() + 4, frame.end()), board, towns, out, error))
        return false;
    back = std::get<InputMessage>(out);
    return true;
}

} // namespace

int main() {
    CHECK(kProtocolVersion == 30);
    // A key (Return, 13) on the second stage announcement, and a click on the year balance.
    InputMessage key;
    key.slot = 2;
    key.kind = InputKind::ShowSkip;
    key.key = 13;
    key.repeat = true;
    key.x = int32_t(SkipShow::Announcement);
    key.y = 2;
    InputMessage back;
    CHECK(decodes(key, back) && back == key);
    InputMessage click = key;
    click.key = 0;
    click.repeat = false;
    click.button = 3; // the right button: Escape of BILANZ (seg8:99DC)
    click.x = int32_t(SkipShow::Balance);
    click.y = 0;
    CHECK(decodes(click, back) && back == click);
    InputMessage victory = key;
    victory.x = int32_t(SkipShow::Victory);
    victory.y = 0;
    CHECK(decodes(victory, back) && back == victory);
    // Malformed: no show, a negative count, neither or both of key and button.
    InputMessage m = key;
    m.x = kSkipShows;
    CHECK(!decodes(m, back));
    m = key;
    m.x = -1;
    CHECK(!decodes(m, back));
    m = key;
    m.y = -1;
    CHECK(!decodes(m, back));
    m = key;
    m.key = 0;
    CHECK(!decodes(m, back));
    m = key;
    m.button = 1;
    CHECK(!decodes(m, back));
    CHECK(showSkipValid(27, 0, 1, 0) && showSkipValid(0, 1, 3, 9) && !showSkipValid(0, 6, 0, 0));
    // The kind after ShowSkip does not exist.
    {
        std::vector<uint8_t> bytes = ProtocolCodec::encode(key);
        bytes[6] = kInputKinds;
        const Board board;
        Message out;
        std::string error;
        CHECK(!ProtocolCodec::decode(std::vector<uint8_t>(bytes.begin() + 4, bytes.end()), board, {}, out, error));
    }

    // The host takes it only for the same show, still running, with the same count: a key
    // that comes after the show's end (or for the one before) reaches no other window.
    const int32_t ann = int32_t(SkipShow::Announcement), fin = int32_t(SkipShow::Finish);
    CHECK(showSkipApplies(ann, 3, ann, true, 3));
    CHECK(!showSkipApplies(ann, 3, ann, false, 3)); // ended at the host
    CHECK(!showSkipApplies(ann, 2, ann, true, 3));  // an earlier announcement's key
    CHECK(!showSkipApplies(ann, 3, fin, true, 3));  // another show in front there

    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
