// SPDX-License-Identifier: GPL-3.0-only
// Tests of the session protocol (src/protocol.hpp, stage B1): every message through the
// codec and a byte-wise frame reader, a viewer's PublicState over the wire, Hello
// matching, bounds, and fuzzed frames (mutated, cut, extended, random) that must be
// refused or decode to valid fields, never crash.
#include "protocol.hpp"
#include "save.hpp"
#include "snapshot.hpp"

#include <cstdio>
#include <stdexcept>
#include <random>
#include <sstream>
#include <string>
#include <vector>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

namespace {

Board ring(std::vector<Town>& towns) {
    Board b;
    b.fields.resize(13);
    static constexpr uint16_t odd[6] = {3, 1, 5, 2, 3, 5};
    for (int i = 0; i < 13; ++i) {
        Field& f = b.fields[size_t(i)];
        f.x = uint8_t(i * 10);
        f.kind = i % 2 ? odd[size_t(i / 2)] : uint16_t(4);
        f.next = {Field::kNone, int16_t((i + 1) % 13), Field::kNone, int16_t((i + 12) % 13)};
        if (i % 2) continue;
        Town t;
        t.x = f.x;
        t.name = i == 0 ? "London" : i == 12 ? "Rom" : "Stadt" + std::to_string(i);
        for (int e = 0; e < 4; ++e) {
            t.entries[size_t(e)].name = "Haus" + std::to_string(e);
            t.entries[size_t(e)].value = uint32_t(20000 + 15000 * e + 1000 * i);
        }
        towns.push_back(t);
    }
    b.fields[0].kind = 6;
    b.fields[12].kind = 6;
    return b;
}

// Everything of a PublicState as text.
std::string text(const PublicState& s) {
    std::ostringstream o;
    o << s.viewer() << ' ' << int(s.phase()) << ' ' << s.currentPlayer() << ' ' << s.calendar().month << ' '
      << s.calendar().year << ' ' << s.calendar().inflation << ' ' << s.origin() << ' ' << s.destination() << ' '
      << s.remainingStages() << ' ' << s.allowance() << ' ' << s.stepsTaken() << ' ' << s.moveComplete() << ' '
      << s.routeMaskForDisplay() << ' ' << s.drago().holder << ' ' << s.drago().form << ' ' << s.propertyMode() << ' '
      << s.yellowCardPending() << ' ' << s.nailsInWater() << ' ' << s.eastOpen() << ' ' << int(s.investmentOffer())
      << ' ' << s.obstacleQuestion().card << ' ' << int(s.obstacleQuestion().direction) << '\n';
    for (int p = 0; p < kPlayerSlots; ++p) {
        const PlayerSlot& pl = s.players()[size_t(p)];
        const PlayerMoney& m = s.economy().money(p);
        o << int(pl.status) << ' ' << pl.flags << ' ' << pl.field << ' ' << s.playerName(p) << ' ' << s.handCount(p)
          << ' ' << m.cash << ' ' << m.monthFlow << ' ' << m.creditDebt << ' ' << m.monthlyIncome << ' '
          << m.propertyValue << ' ' << m.yearRent << ' ' << m.yearFlow << ' ' << m.worth[0] << ' ' << m.worth[1] << '\n';
    }
    for (size_t t = 0; t < s.economy().townCount(); ++t) {
        o << int(s.economy().town(int(t)).wholeOwner);
        for (const PropertyState& e : s.economy().town(int(t)).entries)
            o << ' ' << int(e.owner) << ':' << e.burden << ':' << int(e.landlord) << ':' << int(e.monthsLeft);
        o << '\n';
    }
    for (uint16_t d : s.distanceTable()) o << d << ' ';
    for (int r : s.ranking()) o << 'r' << r;
    for (const CardOffer& c : s.shopOffers()) o << ' ' << c.type << ':' << c.position;
    if (s.viewer() >= 0)
        for (uint8_t slot : s.hand(s.viewer())) o << ' ' << int(slot) << '=' << s.cardTypeOfSlot(slot);
    for (const Obstacle& ob : s.obstacles().slots())
        if (ob.type) o << " o" << ob.type << ',' << ob.duration << ',' << ob.x << ',' << ob.y << ',' << ob.field << ',' << ob.amount;
    return o.str();
}

const Board* theBoard = nullptr; // the test board (set in main)

// Encodes, feeds the frame byte by byte and decodes.
bool roundTrip(const Message& m, const std::vector<Town>& towns, Message& out) {
    const std::vector<uint8_t> frame = ProtocolCodec::encode(m);
    FrameReader reader;
    std::optional<std::vector<uint8_t>> body;
    bool ok = true;
    for (uint8_t b : frame) {
        CHECK(!body);
        reader.push(&b, 1);
        body = reader.next(ok);
        CHECK(ok);
    }
    std::string error;
    return body && ProtocolCodec::decode(*body, *theBoard, towns, out, error) && reader.buffered() == 0;
}

} // namespace

int main() {
    std::vector<Town> towns;
    const Board board = ring(towns);
    theBoard = &board;
    const std::array<uint8_t, kPlayerSlots> slots{1, 1, 2, 0, 0, 0, 0, 0};
    Game g(board, towns, slots, 20, 7);
    std::array<std::string, kPlayerSlots> names;
    names[0] = "Jürgen";
    names[1] = "Zoë";
    g.setPlayerNames(names);
    std::vector<std::vector<uint8_t>> corpus; // valid frames for the fuzzing below

    // Hello.
    {
        const HelloMessage mine = ProtocolCodec::hello(board, towns, Edition::GermanRetail, "Jürgen");
        CHECK(mine.rules == kRulesRevision && mine.saveFormat == kSaveFormat && mine.exeSha256[0] == 0xaa);
        Message out;
        CHECK(roundTrip(mine, towns, out));
        const HelloMessage& h = std::get<HelloMessage>(out);
        CHECK(h.name == "Jürgen" && h.exeSha256 == mine.exeSha256 && h.dataFingerprint == mine.dataFingerprint);
        CHECK(ProtocolCodec::mismatch(mine, h).empty());
        HelloMessage other = h;
        other.rules += 1;
        CHECK(!ProtocolCodec::mismatch(mine, other).empty());
        other = h;
        other.exeSha256[5] ^= 1;
        CHECK(!ProtocolCodec::mismatch(mine, other).empty());
        CHECK(!ProtocolCodec::mismatch(mine, ProtocolCodec::hello(board, towns, Edition::EnglishRetail, "x")).empty());
        std::vector<Town> changed = towns;
        changed[1].entries[0].value += 1;
        CHECK(!ProtocolCodec::mismatch(mine, ProtocolCodec::hello(board, changed, Edition::GermanRetail, "x")).empty());
        HelloMessage bad = mine;
        bad.name = std::string("\xC0\xAF"); // an overlong '/'
        const std::vector<uint8_t> frame = ProtocolCodec::encode(bad);
        std::string error;
        CHECK(!ProtocolCodec::decode(std::vector<uint8_t>(frame.begin() + 4, frame.end()), board, towns, out, error));
        bad.name = std::string(kMaxNameBytes + 1, 'a');
        bool threw = false;
        try { ProtocolCodec::encode(bad); } catch (const std::length_error&) { threw = true; }
        CHECK(threw);
        corpus.push_back(ProtocolCodec::encode(mine));
    }
    // Command, Ack, Event, PresentationDone, SnapshotRequest.
    {
        Command c;
        c.session = 9;
        c.id = 1234567890123ull;
        c.expectedRevision = kAnyRevision;
        c.client = 3;
        c.slot = 2;
        c.kind = CommandKind::PlayCard;
        c.a = 5;
        c.b = -1;
        Message out;
        CHECK(roundTrip(CommandMessage{c}, towns, out));
        const Command& d = std::get<CommandMessage>(out).command;
        CHECK(d.session == 9 && d.id == c.id && d.expectedRevision == kAnyRevision && d.client == 3 && d.slot == 2
              && d.kind == CommandKind::PlayCard && d.a == 5 && d.b == -1);
        corpus.push_back(ProtocolCodec::encode(CommandMessage{c}));
        AckMessage ack;
        ack.client = 3;
        ack.id = 77;
        ack.result.reason = Rejection::NoHostView;
        ack.result.revision = 41;
        CHECK(roundTrip(ack, towns, out));
        const AckMessage& a = std::get<AckMessage>(out);
        CHECK(a.id == 77 && !a.result.accepted && a.result.reason == Rejection::NoHostView && a.result.revision == 41);
        corpus.push_back(ProtocolCodec::encode(ack));
        ack.result.accepted = true; // accepted with a reason: inconsistent
        CHECK(!roundTrip(ack, towns, out));
        for (int reason = 0; reason < kRejectionCount; ++reason) { // every reason crosses the wire
            AckMessage any;
            any.id = uint64_t(reason);
            any.result.reason = Rejection(reason);
            any.result.accepted = reason == 0;
            CHECK(roundTrip(any, towns, out) && std::get<AckMessage>(out).result.reason == Rejection(reason));
        }
        {
            AckMessage beyond;
            std::vector<uint8_t> frame = ProtocolCodec::encode(beyond);
            frame[4 + 1 + 4 + 8 + 1] = uint8_t(kRejectionCount); // type, client, id, accepted, then the reason
            std::string error;
            CHECK(!ProtocolCodec::decode(std::vector<uint8_t>(frame.begin() + 4, frame.end()), board, towns, out, error));
        }
        for (const LogEntry& e : {LogEntry{LogEntry::Type::Command, c, ClockStep{}, RuleKind::MapCanvas, 0, 12},
                                  LogEntry{LogEntry::Type::Clock, Command{},
                                           ClockStep{ClockKind::ComputerCall, CommandKind::CloseStatement, 1, 2},
                                           RuleKind::MapCanvas, 0, 13},
                                  LogEntry{LogEntry::Type::Rule, Command{}, ClockStep{}, RuleKind::Colorcycle, 1, 14}}) {
            EventMessage ev{e, -1};
            CHECK(roundTrip(ev, towns, out));
            const EventMessage& x = std::get<EventMessage>(out);
            CHECK(x.entry.type == e.type && x.entry.revision == e.revision && x.result == -1);
            CHECK(x.entry.command.kind == e.command.kind && x.entry.step.kind == e.step.kind
                  && x.entry.step.call == e.step.call && x.entry.step.a == e.step.a && x.entry.rule == e.rule
                  && x.entry.value == e.value);
            corpus.push_back(ProtocolCodec::encode(ev));
        }
        CHECK(roundTrip(PresentationDoneMessage{PresentationDone{99, 4}}, towns, out));
        CHECK(std::get<PresentationDoneMessage>(out).done.pending == 99 && std::get<PresentationDoneMessage>(out).done.client == 4);
        corpus.push_back(ProtocolCodec::encode(PresentationDoneMessage{PresentationDone{99, 4}}));
        CHECK(roundTrip(SnapshotRequestMessage{55}, towns, out) && std::get<SnapshotRequestMessage>(out).lastRevision == 55);
        corpus.push_back(ProtocolCodec::encode(SnapshotRequestMessage{55}));
        // Pending, the mirror and the cues (stages B4a / B4b).
        CHECK(roundTrip(PendingMessage{12, ClockKind::SettleLastField}, towns, out)
              && std::get<PendingMessage>(out).kind == ClockKind::SettleLastField);
        corpus.push_back(ProtocolCodec::encode(PendingMessage{12, ClockKind::SettleLastField}));
        const uint64_t hostBefore = SnapshotCodec::hash(g);
        const uint32_t rngBefore = g.sessionRandom().state();
        const std::string mirrorText = SnapshotCodec::encodeFor(g, 0, 7);
        // The mirror's deck positions come from its own generator: the host's game and its
        // generator are untouched.
        CHECK(SnapshotCodec::hash(g) == hostBefore && g.sessionRandom().state() == rngBefore);
        CHECK(SnapshotCodec::encodeFor(g, 0, 7) == mirrorText && SnapshotCodec::encodeFor(g, 0, 8) != mirrorText);
        CHECK(roundTrip(MirrorMessage{9, mirrorText}, towns, out) && std::get<MirrorMessage>(out).text == mirrorText);
        CHECK(mirrorText.size() > 1000 && !roundTrip(MirrorMessage{9, "bad\tbyte"}, towns, out));
        // Protocol 15 (seg2:69AD on the owner's screen): a human's roll that can be taken back
        // reaches the mirror as that fact only (not the save before it with its generator);
        // the mirror's window may cancel, the mirror itself never restores anything.
        {
            Game host(board, towns, slots, 20, 7), mirror(board, towns, slots, 20, 3);
            host.setRandomEvents(false);
            host.setSpinPresentation(true);
            CHECK(host.currentPlayer() >= 0 && !host.isComputer(host.currentPlayer()));
            std::string why;
            CHECK(SnapshotCodec::applyMirror(mirror, SnapshotCodec::encodeFor(host, 1, 1), why) && !mirror.rollCancellable());
            const std::string before = SaveCodec::encode(host);
            CHECK(host.roll() && host.rollCancellable());
            const std::string rolled = SnapshotCodec::encodeFor(host, 1, 1);
            CHECK(rolled.find(before) == std::string::npos);
            CHECK(SnapshotCodec::applyMirror(mirror, rolled, why) && mirror.rollCancellable());
            CHECK(!mirror.cancelRoll(false) && mirror.rollCancellable() && mirror.spinPending());
            CHECK(host.cancelRoll(false) && !host.rollCancellable());
            CHECK(SnapshotCodec::applyMirror(mirror, SnapshotCodec::encodeFor(host, 1, 1), why) && !mirror.rollCancellable());
        }
        CuesMessage cues;
        cues.sounds.push_back(SoundCue{2, 19, 0, 5, 0});
        cues.sounds.push_back(SoundCue{-1, 0, 0, 6, 620}); // a pause
        cues.films.push_back(FilmCue{4, 1, "Punch.wav"});
        cues.music = {"f3", "a1"};
        CHECK(roundTrip(cues, towns, out));
        const CuesMessage& back = std::get<CuesMessage>(out);
        CHECK(back.sounds.size() == 2 && back.sounds[1].pauseMs == 620 && back.films.size() == 1
              && std::string(back.films[0].sound) == "Punch.wav" && back.music == cues.music);
        corpus.push_back(ProtocolCodec::encode(cues));
        cues.music = {"F3"}; // only a-z / 0-9
        CHECK(!roundTrip(cues, towns, out));
        // The host's presentations (recomp, version 7) and a joiner's seat request.
        std::string error;
        ShowState show;
        show.announceSerial = 3;
        show.announceActive = true;
        show.finishSerial = 2;
        show.balanceSerial = 1;
        show.balanceActive = true;
        CHECK(roundTrip(ShowMessage{show}, towns, out) && std::get<ShowMessage>(out).show == show);
        corpus.push_back(ProtocolCodec::encode(ShowMessage{show}));
        // Protocol 19 at the end: finish passes, victory flag, an empty VictoryProgress, eight
        // vehicle animations.
        constexpr size_t kTail22 = 6 * 4 + 4 + 4 + 1 + 4 + 4; // protocol 22: Dr. Drago's frames, the pass, the label turn; 24: lost slots; 29: scene notice, start
        constexpr size_t kTail21 = 1 + 1 + 1 + kTail22; // protocol 21: no closed notices, the cycle flag and phase
        constexpr size_t kTail20 = 4 + 1 + 4 + 2 + kTail21; // protocol 20: film serial, flag, frames; subtitle
        constexpr size_t kAnimBytes = kPlayerSlots * 16 + kTail20; // the vehicles and what follows them
        constexpr size_t kTail19 = 4 + 1 + 4 + 3 * (4 + 4 + 1 + 1) + kAnimBytes;
        auto badShow = ProtocolCodec::encode(ShowMessage{show});
        // viewZoom, before the clock, the ops count, views, animations, the seed, the ambient
        // origin (26 bytes), the announcement and balance progress: a flag is 0 or 1
        badShow[badShow.size() - kTail19 - (4 + 5 * 10) - (4 + 4 * AnnounceProgress::kStates + 4 + 4 + 2 * 10) - 26 - 1] = 2;
        CHECK(!ProtocolCodec::decode(std::vector<uint8_t>(badShow.begin() + 4, badShow.end()), board, towns, out, error));
        // Protocol 15: the host's light seed and ambient list origin go through; an ambient
        // origin below -1 is refused.
        ShowState seeded = show;
        seeded.announceSeed = 0x12345679u;
        seeded.ambientX = 76;
        seeded.ambientY = 86;
        seeded.ambientSince = 40440;
        CHECK(roundTrip(ShowMessage{seeded}, towns, out) && std::get<ShowMessage>(out).show == seeded
              && std::get<ShowMessage>(out).show.announceSeed == 0x12345679u
              && std::get<ShowMessage>(out).show.ambientSince == 40440);
        CHECK(!(seeded == show));
        badShow = ProtocolCodec::encode(ShowMessage{seeded});
        constexpr size_t kCallsBytes = 2 * (4 + 4 + 1 + 1); // protocol 17: two empty AnnounceCalls
        // Protocol 18 / 19: an empty BalanceProgress and the protocol 19 part, at the end.
        constexpr size_t kBalanceBytes = 4 + 5 * (4 + 4 + 1 + 1) + kTail19;
        constexpr size_t kProgressBytes = 4 + 4 * AnnounceProgress::kStates + 4 + 4 + kCallsBytes; // protocol 16
        badShow[(badShow.size() - kBalanceBytes) - kProgressBytes - 9] = 0xFF; // ambientX's high byte: -... below -1
        badShow[(badShow.size() - kBalanceBytes) - kProgressBytes - 12] = 0x00;
        CHECK(!ProtocolCodec::decode(std::vector<uint8_t>(badShow.begin() + 4, badShow.end()), board, towns, out, error));
        // Protocol 16: the host's announcement loop goes through; a state entered before
        // pass -1, a negative pass count or key pass below -1 is refused, a short one too.
        ShowState followed = seeded;
        followed.announceProgress.passes = 352;
        followed.announceProgress.entered = {{-1, -1, 21, 140, 255, 331, -1}};
        followed.announceProgress.keys = 1;
        followed.announceProgress.keyPass = 251;
        CHECK(roundTrip(ShowMessage{followed}, towns, out) && std::get<ShowMessage>(out).show == followed
              && std::get<ShowMessage>(out).show.announceProgress.entered[5] == 331);
        CHECK(!(followed == seeded));
        for (const size_t back : {kProgressBytes - 3, kCallsBytes + 9, kCallsBytes + 1}) { // passes, entered[6], keyPass: high bytes
            auto bad = ProtocolCodec::encode(ShowMessage{followed});
            bad[(bad.size() - kBalanceBytes) - back] = 0x80;
            CHECK(!ProtocolCodec::decode(std::vector<uint8_t>(bad.begin() + 4, bad.end()), board, towns, out, error));
        }
        {
            auto bad = ProtocolCodec::encode(ShowMessage{followed});
            bad[(bad.size() - kBalanceBytes) - kCallsBytes - 12] = 0xFE; // entered[6] = -2 (little endian, before keys and keyPass)
            for (size_t i = (bad.size() - kBalanceBytes) - kCallsBytes - 11; i < (bad.size() - kBalanceBytes) - kCallsBytes - 8; ++i) bad[i] = 0xFF;
            CHECK(!ProtocolCodec::decode(std::vector<uint8_t>(bad.begin() + 4, bad.end()), board, towns, out, error));
            auto shortShow = ProtocolCodec::encode(ShowMessage{followed});
            shortShow.resize(shortShow.size() - 2);
            CHECK(!ProtocolCodec::decode(std::vector<uint8_t>(shortShow.begin() + 4, shortShow.end()), board, towns, out, error));
        }
        // Protocol 17: the host loop's talk / cue answers go through; a toggle count above
        // the bound, toggles out of order or beyond the calls, a base beyond them are refused.
        {
            ShowState posed = followed;
            for (int i = 0; i < 300; ++i) posed.announceProgress.talk.record((i / 3) % 2 == 1);
            for (int i = 0; i < 40; ++i) posed.announceProgress.cue.record(i >= 33);
            CHECK(posed.announceProgress.talk.toggles.size() == AnnounceCalls::kMaxToggles
                  && posed.announceProgress.cue.toggles.size() == 1);
            CHECK(roundTrip(ShowMessage{posed}, towns, out) && std::get<ShowMessage>(out).show == posed);
            CHECK(!(posed == followed));
            const auto good = ProtocolCodec::encode(ShowMessage{posed});
            const size_t cueAt = (good.size() - kBalanceBytes) - (4 + 4 + 1 + 1 + 4); // the cue record: calls, base, value, count, one toggle
            auto decodes = [&](const std::vector<uint8_t>& b) {
                return ProtocolCodec::decode(std::vector<uint8_t>(b.begin() + 4, b.end()), board, towns, out, error);
            };
            auto bad = good;
            bad[cueAt + 9] = 2; // two toggles announced, one there (short)
            CHECK(!decodes(bad));
            bad = good;
            bad[cueAt + 10] = 40; // the toggle at call 40 == calls
            CHECK(!decodes(bad));
            bad = good;
            bad[cueAt + 4] = 41; // base 41 > calls 40
            CHECK(!decodes(bad));
            bad = good;
            bad[cueAt + 8] = 2; // a flag is 0 or 1
            CHECK(!decodes(bad));
            const size_t talkAt = cueAt - (4 + 4 + 1 + 1 + 4 * AnnounceCalls::kMaxToggles);
            bad = good;
            bad[talkAt + 9] = uint8_t(AnnounceCalls::kMaxToggles + 1); // above the bound
            CHECK(!decodes(bad));
            bad = good;
            bad[talkAt + 10 + 4] = bad[talkAt + 10]; // the second toggle equal to the first
            bad[talkAt + 10 + 5] = bad[talkAt + 11];
            bad[talkAt + 10 + 6] = bad[talkAt + 12];
            bad[talkAt + 10 + 7] = bad[talkAt + 13];
            CHECK(!decodes(bad));
            AnnounceCalls broken = posed.announceProgress.cue;
            broken.toggles.push_back(1); // out of order: the encoder refuses it
            posed.announceProgress.cue = broken;
            bool threw = false;
            try { ProtocolCodec::encode(ShowMessage{posed}); } catch (const std::length_error&) { threw = true; }
            CHECK(threw);
        }
        // Protocol 18: the host's year balance goes through; a negative pass count, a toggle
        // beyond its calls or a short record is refused, an invalid one is not encoded.
        {
            ShowState balance = followed;
            BalanceProgress& b = balance.balanceProgress;
            b.passes = 120;
            for (int i = 0; i < 120; ++i) {
                b.voice.record(i < 90);
                b.talk.record(i % 7 < 3);
                b.clicks.record(i == 95);
                b.escapes.record(false);
                b.ends.record(false);
            }
            CHECK(b.valid() && b.clickBefore(95) && !b.clickBefore(96) && !b.escapeBefore(10));
            CHECK(roundTrip(ShowMessage{balance}, towns, out) && std::get<ShowMessage>(out).show == balance);
            CHECK(!(balance == followed));
            auto decodes = [&](const std::vector<uint8_t>& bytes) {
                return ProtocolCodec::decode(std::vector<uint8_t>(bytes.begin() + 4, bytes.end()), board, towns, out, error);
            };
            const auto good = ProtocolCodec::encode(ShowMessage{balance});
            // At the end: escapes and ends (one call value, no toggle: 10 bytes each), clicks
            // (two toggles: 18), then the protocol 19 part.
            const size_t clicksAt = good.size() - kTail19 - 10 - 10 - 18;
            auto bad = good;
            bad[clicksAt + 10] = 120; // the first toggle at call 120 == calls
            CHECK(!decodes(bad));
            bad = good;
            bad[clicksAt - 1] = 0x80; // the talk record's last toggle negative
            CHECK(!decodes(bad));
            const size_t passesAt = clicksAt - (10 + 4 * b.talk.toggles.size()) - (10 + 4) - 4;
            CHECK(good[passesAt] == 120);
            bad = good;
            bad[passesAt + 3] = 0x80; // passes < 0
            CHECK(!decodes(bad));
            bad = good;
            bad.resize(bad.size() - 1);
            CHECK(!decodes(bad));
            b.clicks.toggles.push_back(3); // out of order: the encoder refuses it
            bool threw = false;
            try { ProtocolCodec::encode(ShowMessage{balance}); } catch (const std::length_error&) { threw = true; }
            CHECK(threw);
        }
        // Protocol 19: the host's finish passes and victory go through; a negative pass count,
        // a flag out of range, a victory record with a toggle beyond its calls or a short one
        // is refused, an invalid one is not encoded.
        {
            ShowState finale = followed;
            finale.finishActive = true;
            finale.finishPasses = 421;
            finale.victoryActive = true;
            VictoryProgress& v = finale.victoryProgress;
            v.passes = 300;
            for (int i = 0; i < 300; ++i) {
                v.talk.record(i % 9 < 4);
                v.cue.record(i == 200);
                if (i != 200) v.playing.record(i < 290);
            }
            CHECK(v.valid() && v.playing.calls == 299);
            CHECK(roundTrip(ShowMessage{finale}, towns, out) && std::get<ShowMessage>(out).show == finale
                  && std::get<ShowMessage>(out).show.finishPasses == 421);
            CHECK(!(finale == followed));
            ShowState moved = finale;
            ++moved.finishPasses;
            CHECK(!(moved == finale)); // every pass is a reason to send
            auto decodes = [&](const std::vector<uint8_t>& bytes) {
                return ProtocolCodec::decode(std::vector<uint8_t>(bytes.begin() + 4, bytes.end()), board, towns, out, error);
            };
            const auto good = ProtocolCodec::encode(ShowMessage{finale});
            // At the end (before the vehicles): playing (one toggle: 14 bytes), cue (two toggles:
            // 18), talk (64: 266), the victory's passes, its flag, the finish's passes.
            const size_t playingAt = good.size() - kAnimBytes - 14;
            const size_t passesAt = playingAt - 18 - (10 + 4 * v.talk.toggles.size()) - 4;
            CHECK(good[passesAt] == 300 % 256 && good[passesAt - 1] == 1 && good[passesAt - 5] == 421 % 256);
            auto bad = good;
            bad[passesAt + 3] = 0x80; // victory passes < 0
            CHECK(!decodes(bad));
            bad = good;
            bad[passesAt - 1] = 2; // the victory flag is 0 or 1
            CHECK(!decodes(bad));
            bad = good;
            bad[passesAt - 2] = 0x80; // finish passes < 0
            CHECK(!decodes(bad));
            bad = good;
            bad[playingAt + 10] = 44; // the toggle at call 300 > calls 299 (300 = 0x12C: low byte 0x2C)
            bad[playingAt + 11] = 1;
            CHECK(!decodes(bad));
            bad = good;
            bad.resize(bad.size() - 1);
            CHECK(!decodes(bad));
            v.cue.toggles.push_back(5); // out of order: the encoder refuses it
            bool threw = false;
            try { ProtocolCodec::encode(ShowMessage{finale}); } catch (const std::length_error&) { threw = true; }
            CHECK(threw);
            finale.victoryProgress = VictoryProgress{};
            finale.finishPasses = -1;
            threw = false;
            try { ProtocolCodec::encode(ShowMessage{finale}); } catch (const std::length_error&) { threw = true; }
            CHECK(threw);
        }
        // Protocol 19: the host's vehicle animations go through; a key, base or countdown out
        // of range is refused, an invalid one is not encoded.
        {
            ShowState anims = followed;
            anims.vehicleAnims[1] = VehicleAnimState{19, 1686, 2, 0};
            anims.vehicleAnims[3] = VehicleAnimState{VehicleAnimState::kMaxKey, 0xFFFFFFF0u, 3, -3};
            CHECK(roundTrip(ShowMessage{anims}, towns, out) && std::get<ShowMessage>(out).show == anims
                  && std::get<ShowMessage>(out).show.vehicleAnims[1].start == 1686);
            CHECK(!(anims == followed));
            auto decodes = [&](const std::vector<uint8_t>& bytes) {
                return ProtocolCodec::decode(std::vector<uint8_t>(bytes.begin() + 4, bytes.end()), board, towns, out, error);
            };
            const auto good = ProtocolCodec::encode(ShowMessage{anims});
            const size_t at = good.size() - kAnimBytes + 16; // vehicle 1: key, start, base, countdown
            CHECK(good[at] == 19 && good[at + 4] == 1686 % 256 && good[at + 8] == 2);
            auto bad = good;
            bad[at] = uint8_t(VehicleAnimState::kMaxKey + 1); // key above the last animation
            CHECK(!decodes(bad));
            bad = good;
            bad[at] = 0xFE, bad[at + 1] = bad[at + 2] = bad[at + 3] = 0xFF; // key -2
            CHECK(!decodes(bad));
            bad = good;
            bad[at + 8] = 4; // base: frames 0..3
            CHECK(!decodes(bad));
            bad = good;
            bad[at + 12] = 9; // countdown above 8
            CHECK(!decodes(bad));
            bad = good;
            bad.resize(bad.size() - 1);
            CHECK(!decodes(bad));
            anims.vehicleAnims[5].base = 7;
            bool threw = false;
            try { ProtocolCodec::encode(ShowMessage{anims}); } catch (const std::length_error&) { threw = true; }
            CHECK(threw);
        }
        // Protocol 20: the host's card film and subtitle text go through; a negative serial,
        // a flag out of range, frames beyond kMaxFilmFrames or a short one is refused, an
        // invalid one is not encoded.
        {
            ShowState film = followed;
            film.filmSerial = 3;
            film.filmActive = true;
            film.filmFrames = 47;
            film.subtitle = 42111;
            CHECK(roundTrip(ShowMessage{film}, towns, out) && std::get<ShowMessage>(out).show == film
                  && std::get<ShowMessage>(out).show.filmFrames == 47 && std::get<ShowMessage>(out).show.subtitle == 42111);
            CHECK(!(film == followed));
            ShowState next = film;
            ++next.filmFrames;
            CHECK(!(next == film)); // every film frame is a reason to send
            next = film;
            next.subtitle = 0;
            CHECK(!(next == film)); // so is every subtitle change
            auto decodes = [&](const std::vector<uint8_t>& bytes) {
                return ProtocolCodec::decode(std::vector<uint8_t>(bytes.begin() + 4, bytes.end()), board, towns, out, error);
            };
            const auto good = ProtocolCodec::encode(ShowMessage{film});
            const size_t at = good.size() - kTail20; // serial, flag, frames, subtitle
            CHECK(good[at] == 3 && good[at + 4] == 1 && good[at + 5] == 47 && good[at + 9] == 42111 % 256);
            auto bad = good;
            bad[at + 3] = 0x80; // serial < 0
            CHECK(!decodes(bad));
            bad = good;
            bad[at + 4] = 2; // the flag is 0 or 1
            CHECK(!decodes(bad));
            bad = good;
            bad[at + 8] = 0x80; // frames < 0
            CHECK(!decodes(bad));
            bad = good;
            bad[at + 5] = 0xFF, bad[at + 6] = 0xFF, bad[at + 7] = 0xFF, bad[at + 8] = 0x7F; // frames beyond the bound
            CHECK(!decodes(bad));
            bad = good;
            bad.resize(bad.size() - 1);
            CHECK(!decodes(bad));
            for (const auto& broken : {std::make_pair(-1, 0), std::make_pair(0, -1), std::make_pair(0, kMaxFilmFrames + 1)}) {
                ShowState wrong = film;
                wrong.filmSerial = broken.first;
                wrong.filmFrames = broken.second;
                bool threw = false;
                try { ProtocolCodec::encode(ShowMessage{wrong}); } catch (const std::length_error&) { threw = true; }
                CHECK(threw);
            }
            film.filmFrames = kMaxFilmFrames;
            CHECK(roundTrip(ShowMessage{film}, towns, out) && std::get<ShowMessage>(out).show == film);
            // Protocol 21: the notices the host closed by seg6:0FB4's timeout (increasing, at
            // most 32) and its standing water cycle; out of order, too many or a phase beyond 9
            // is refused, and the encoder refuses to write them.
            ShowState closed = film;
            closed.computerClosed = {0, 7, 12};
            closed.cycleHeld = true;
            closed.cyclePhase = 9;
            CHECK(roundTrip(ShowMessage{closed}, towns, out) && std::get<ShowMessage>(out).show == closed
                  && std::get<ShowMessage>(out).show.closedByHost(7) && !std::get<ShowMessage>(out).show.closedByHost(8));
            CHECK(!(closed == film));
            const auto tail = ProtocolCodec::encode(ShowMessage{closed});
            const size_t list = tail.size() - kTail22 - (1 + 3 * 4 + 2); // count, three seqs, flag, phase
            const size_t flag = tail.size() - kTail22 - 2;
            CHECK(tail[list] == 3 && tail[list + 5] == 7 && tail[flag] == 1 && tail[flag + 1] == 9);
            bad = tail;
            bad[list + 5] = 13; // 0, 13, 12: not increasing
            CHECK(!decodes(bad));
            bad = tail;
            bad[list + 4] = 0xFF; // a negative seq
            CHECK(!decodes(bad));
            bad = tail;
            bad[list] = 4; // one seq more than sent: the flag and phase are read as its bytes, too short
            CHECK(!decodes(bad));
            bad = tail;
            bad[list] = 33; // more than kMaxComputerClosed
            CHECK(!decodes(bad));
            bad = tail;
            bad[flag] = 2; // the flag is 0 or 1
            CHECK(!decodes(bad));
            bad = tail;
            bad[flag + 1] = 10; // the phase is 0..9
            CHECK(!decodes(bad));
            ShowState full = closed;
            full.computerClosed.clear();
            for (int32_t i = 0; i < int32_t(ShowState::kMaxComputerClosed); ++i) full.computerClosed.push_back(3 * i);
            CHECK(roundTrip(ShowMessage{full}, towns, out) && std::get<ShowMessage>(out).show == full);
            for (int broken = 0; broken < 3; ++broken) {
                ShowState wrong = closed;
                if (broken == 0) wrong.computerClosed = {5, 5};
                else if (broken == 1) { wrong = full; wrong.computerClosed.push_back(1000); }
                else wrong.cyclePhase = 10;
                bool threw = false;
                try { ProtocolCodec::encode(ShowMessage{wrong}); } catch (const std::length_error&) { threw = true; }
                CHECK(threw);
            }
            // Protocol 22: Dr. Drago's frames and the label's turn go through; a record, frame,
            // countdown or turn out of range or a short message is refused, an invalid state is
            // not encoded.
            ShowState drago = closed;
            drago.dragoAnim = DragoAnimState{DragoAnimState::kRecords - 1, 5, -1, 24, 3, 8, 0xFFFFFFF0u};
            drago.labelTurn = 77;
            CHECK(roundTrip(ShowMessage{drago}, towns, out) && std::get<ShowMessage>(out).show == drago && !(drago == closed));
            const auto dg = ProtocolCodec::encode(ShowMessage{drago});
            const size_t da = dg.size() - kTail22;
            CHECK(dg[da] == DragoAnimState::kRecords - 1 && dg[da + 4] == 5 && dg[da + 12] == 24 && dg[da + 24] == 0xF0
                  && dg[da + 28] == 77);
            for (const auto& [offset, value] : {std::make_pair(0, DragoAnimState::kRecords), std::make_pair(4, 8),
                                                std::make_pair(8, 9), std::make_pair(12, DragoAnimState::kRecords),
                                                std::make_pair(16, 8), std::make_pair(20, 9)}) {
                bad = dg;
                bad[da + size_t(offset)] = uint8_t(value);
                CHECK(!decodes(bad));
            }
            bad = dg;
            bad[da + 12] = 0xFE, bad[da + 13] = bad[da + 14] = bad[da + 15] = 0xFF; // record -2
            CHECK(!decodes(bad));
            bad = dg;
            bad[da + 28] = 0xFE, bad[da + 29] = bad[da + 30] = bad[da + 31] = 0xFF; // label turn -2
            CHECK(!decodes(bad));
            bad = dg;
            bad.resize(bad.size() - 1);
            CHECK(!decodes(bad));
            for (int broken = 0; broken < 2; ++broken) {
                ShowState wrong = drago;
                if (broken == 0) wrong.dragoAnim.secondCountdown = -9;
                else wrong.labelTurn = -2;
                bool threw = false;
                try { ProtocolCodec::encode(ShowMessage{wrong}); } catch (const std::length_error&) { threw = true; }
                CHECK(threw);
            }
        }
        badShow = ProtocolCodec::encode(ShowMessage{show});
        badShow[5] = 0xFF; // a negative count
        badShow[8] = 0xFF;
        CHECK(!ProtocolCodec::decode(std::vector<uint8_t>(badShow.begin() + 4, badShow.end()), board, towns, out, error));
        CHECK(roundTrip(SeatRequestMessage{7}, towns, out) && std::get<SeatRequestMessage>(out).slot == 7);
        // A human's slot window (protocol 10): in the host's Show and from a network player.
        show.slot = SlotShow{9, true, 41, 37, true, false};
        CHECK(roundTrip(ShowMessage{show}, towns, out) && std::get<ShowMessage>(out).show == show);
        SlotShow slot{4, true, 3, -1, false, true};
        CHECK(roundTrip(SlotShowMessage{slot}, towns, out) && std::get<SlotShowMessage>(out).slot == slot);
        corpus.push_back(ProtocolCodec::encode(SlotShowMessage{slot}));
        auto badSlot = ProtocolCodec::encode(SlotShowMessage{SlotShow{4, true, 3, -2, false, false}});
        CHECK(!ProtocolCodec::decode(std::vector<uint8_t>(badSlot.begin() + 4, badSlot.end()), board, towns, out, error));
        badSlot = ProtocolCodec::encode(SlotShowMessage{slot});
        badSlot[badSlot.size() - 9] = 2; // a flag is 0 or 1 (the last one before the two times)
        CHECK(!ProtocolCodec::decode(std::vector<uint8_t>(badSlot.begin() + 4, badSlot.end()), board, towns, out, error));
        // A notice keeps its maker (protocol 9).
        Notice made;
        made.text = 5321;
        made.actor = 2;
        made.candidate = -1;
        CHECK(roundTrip(NoticesMessage{{made}}, towns, out) && std::get<NoticesMessage>(out).notices[0].actor == 2);
        made.actor = 9; // no such player
        bool refused = false;
        try { refused = !roundTrip(NoticesMessage{{made}}, towns, out); } catch (const std::exception&) { refused = true; }
        CHECK(refused);
        // The input owner's window input (protocol 11).
        InputMessage key;
        key.slot = 3;
        key.kind = InputKind::KeyDown;
        key.key = 13;
        key.mod = 0x40;
        key.repeat = true;
        CHECK(roundTrip(key, towns, out) && std::get<InputMessage>(out) == key);
        InputMessage click;
        click.slot = 1;
        click.kind = InputKind::ButtonDown;
        click.button = 1;
        click.clicks = 2;
        click.x = 838;
        click.y = 710;
        click.anchor = InputAnchor::Right; // protocol 12: relative to its place
        click.base = 1024;
        CHECK(roundTrip(click, towns, out) && std::get<InputMessage>(out) == click);
        { // an unknown anchor or an implausible canvas width is refused
            auto bad = ProtocolCodec::encode(click);
            bad[4 + 1 + 1 + 1 + 4 + 2 + 1 + 1 + 1 + 4 + 4] = kInputAnchors;
            CHECK(!ProtocolCodec::decode(std::vector<uint8_t>(bad.begin() + 4, bad.end()), board, towns, out, error));
            InputMessage tiny = click;
            tiny.base = 10;
            bad = ProtocolCodec::encode(tiny);
            CHECK(!ProtocolCodec::decode(std::vector<uint8_t>(bad.begin() + 4, bad.end()), board, towns, out, error));
        }
        { // protocol 13: a point relative to a window's button, and malformed ones refused
            InputMessage card = click;
            card.anchor = InputAnchor::Control;
            card.window = InputWindow::Cards;
            card.control = 7;
            card.x = 119;
            card.y = 159;
            card.w = 120;
            card.h = 160;
            CHECK(roundTrip(card, towns, out) && std::get<InputMessage>(out) == card);
            auto refused = [&](const InputMessage& m) {
                const auto bytes = ProtocolCodec::encode(m);
                return !ProtocolCodec::decode(std::vector<uint8_t>(bytes.begin() + 4, bytes.end()), board, towns, out, error);
            };
            auto bad = ProtocolCodec::encode(card);
            bad[4 + 1 + 1 + 1 + 4 + 2 + 1 + 1 + 1 + 4 + 4 + 1] = kInputWindows; // no such window
            CHECK(!ProtocolCodec::decode(std::vector<uint8_t>(bad.begin() + 4, bad.end()), board, towns, out, error));
            InputMessage m = card;
            m.control = kMaxInputControls; // no window has that many buttons
            CHECK(refused(m));
            m = card;
            m.w = 0; // a rectangle without a size
            CHECK(refused(m));
            m = card;
            m.h = kMaxAnchorSize + 1;
            CHECK(refused(m));
            m = card;
            m.anchor = InputAnchor::Window;
            m.window = InputWindow::None; // relative to no window
            CHECK(refused(m));
            m.anchor = InputAnchor::Edge;
            m.window = InputWindow::Surroundings;
            CHECK(roundTrip(m, towns, out) && std::get<InputMessage>(out) == m);
            m = card;
            m.anchor = InputAnchor::Map; // a world pixel needs no window size
            m.window = InputWindow::None;
            m.w = m.h = 0;
            CHECK(roundTrip(m, towns, out) && std::get<InputMessage>(out) == m);
        }
        { // the owner's mouse position with every button held (the mask, tester round 3)
            InputMessage motion = click;
            motion.kind = InputKind::Motion;
            motion.button = kMotionButtons;
            CHECK(roundTrip(motion, towns, out) && std::get<InputMessage>(out) == motion);
            motion.button = kMotionButtons + 1;
            auto bad = ProtocolCodec::encode(motion);
            CHECK(!ProtocolCodec::decode(std::vector<uint8_t>(bad.begin() + 4, bad.end()), board, towns, out, error));
            InputMessage press = click;
            press.button = 6; // no such button
            bad = ProtocolCodec::encode(press);
            CHECK(!ProtocolCodec::decode(std::vector<uint8_t>(bad.begin() + 4, bad.end()), board, towns, out, error));
        }
        // The owner's drive-on at a view point (protocol 11).
        CHECK(roundTrip(ViewPassMessage{12, 100, 200, 0xFFFFFFF0u}, towns, out) && std::get<ViewPassMessage>(out).turn == 12
              && std::get<ViewPassMessage>(out).x == 100 && std::get<ViewPassMessage>(out).y == 200
              && std::get<ViewPassMessage>(out).since == 0xFFFFFFF0u); // protocol 23: its time
        auto badPass = ProtocolCodec::encode(ViewPassMessage{12, -1, 200, 0});
        CHECK(!ProtocolCodec::decode(std::vector<uint8_t>(badPass.begin() + 4, badPass.end()), board, towns, out, error));
        { // protocol 22's pass without its time, and one byte short of it, are refused
            const auto pass = ProtocolCodec::encode(ViewPassMessage{12, 100, 200, 7});
            for (size_t cut : {size_t(4), size_t(1)})
                CHECK(!ProtocolCodec::decode(std::vector<uint8_t>(pass.begin() + 4, pass.end() - long(cut)), board, towns, out, error));
            std::vector<uint8_t> longer(pass.begin() + 4, pass.end());
            longer.push_back(0); // a byte too many
            CHECK(!ProtocolCodec::decode(longer, board, towns, out, error));
        }
        { // A computer's window step (protocol 14): round trip, then each bound refused.
            ComputerStepMessage step;
            step.window = ComputerWindow::Sale;
            step.op = 6; // ForcedSaleOp::RowReturn
            step.aux = 4;
            step.flags = kStepActed | kStepResult | kStepExtra;
            CHECK(roundTrip(step, towns, out) && std::get<ComputerStepMessage>(out) == step);
            ComputerStepMessage card;
            card.window = ComputerWindow::Card;
            card.op = 2;
            card.value = 0x0D;
            card.aux = 3;
            CHECK(roundTrip(card, towns, out) && std::get<ComputerStepMessage>(out) == card);
            corpus.push_back(ProtocolCodec::encode(step));
            const auto good = ProtocolCodec::encode(step); // [4] type, [5] window, [6] op, [7..10] value, [11..14] aux, [15] flags
            CHECK(good.size() == 16);
            auto refused = [&](size_t at, uint8_t v) {
                auto bad = good;
                bad[at] = v;
                return !ProtocolCodec::decode(std::vector<uint8_t>(bad.begin() + 4, bad.end()), board, towns, out, error);
            };
            CHECK(refused(5, kComputerWindows)); // no such window
            CHECK(refused(6, 8));                // beyond the sale's ops
            CHECK(refused(10, 0x80));            // value out of range
            CHECK(refused(14, 0x01));            // aux out of range (65536 + 4)
            CHECK(refused(15, 8));               // unknown flags
            auto shortBody = std::vector<uint8_t>(good.begin() + 4, good.end() - 1);
            CHECK(!ProtocolCodec::decode(shortBody, board, towns, out, error));
            ComputerStepMessage menu;
            menu.window = ComputerWindow::Menu;
            menu.op = 2; // ONFIELD has only its close
            bool threw = false;
            try { ProtocolCodec::encode(menu); } catch (const std::length_error&) { threw = true; }
            CHECK(threw);
        }
        // The host's frames (protocol 12).
        CHECK(roundTrip(TickMessage{123456, 7890, 4321, true}, towns, out)
              && std::get<TickMessage>(out) == (TickMessage{123456, 7890, 4321, true}));
        corpus.push_back(ProtocolCodec::encode(click));
        auto badInput = ProtocolCodec::encode(click);
        badInput[6] = kInputKinds; // no such kind
        CHECK(!ProtocolCodec::decode(std::vector<uint8_t>(badInput.begin() + 4, badInput.end()), board, towns, out, error));
        badInput = ProtocolCodec::encode(click);
        badInput[5] = 8; // no such slot
        CHECK(!ProtocolCodec::decode(std::vector<uint8_t>(badInput.begin() + 4, badInput.end()), board, towns, out, error));
        { // the presentation point: revision first, then the message, then the standing vehicle
            InputMessage owner, here;
            owner.revision = 5, owner.field = 12, owner.notice = 3;
            here.revision = 4;
            CHECK(!inputPointReached(owner, here));
            here.revision = 6;
            CHECK(inputPointReached(owner, here));
            here.revision = 5, here.notice = 2;
            CHECK(!inputPointReached(owner, here));
            here.notice = 3, here.field = 11;
            CHECK(!inputPointReached(owner, here));
            here.field = 12, here.moving = true;
            CHECK(!inputPointReached(owner, here));
            here.moving = false;
            CHECK(inputPointReached(owner, here));
            owner.moving = true, here.field = 30;
            CHECK(inputPointReached(owner, here));
            owner.notice = -1; // the owner had no message, this window still shows one
            CHECK(!inputPointReached(owner, here));
        }
        CHECK(roundTrip(InputDoneMessage{2, 77}, towns, out) && std::get<InputDoneMessage>(out).revision == 77
              && std::get<InputDoneMessage>(out).slot == 2);
        // The lobby (protocol 8: a reopened game's waiting slots and the resumed flag).
        LobbyMessage lobby;
        lobby.you = 3;
        lobby.slots[1] = LobbySlot{LobbySlotKind::Waiting, 0, "Bert"};
        lobby.slots[2] = LobbySlot{LobbySlotKind::Remote, 3, "Anna"};
        lobby.resumed = true;
        CHECK(roundTrip(lobby, towns, out));
        const LobbyMessage& lb = std::get<LobbyMessage>(out);
        CHECK(lb.resumed && !lb.started && lb.slots[1].kind == LobbySlotKind::Waiting && lb.slots[1].name == "Bert"
              && lb.slots[2].peer == 3);
        corpus.push_back(ProtocolCodec::encode(lobby));
        auto badLobby = ProtocolCodec::encode(lobby);
        badLobby.back() = 2; // the resumed flag
        CHECK(!ProtocolCodec::decode(std::vector<uint8_t>(badLobby.begin() + 4, badLobby.end()), board, towns, out, error));
        badLobby = ProtocolCodec::encode(lobby);
        badLobby[4 + 1 + 4] = 5; // slot 0's kind beyond Waiting
        CHECK(!ProtocolCodec::decode(std::vector<uint8_t>(badLobby.begin() + 4, badLobby.end()), board, towns, out, error));
        corpus.push_back(ProtocolCodec::encode(SeatRequestMessage{3}));
        auto badSeat = ProtocolCodec::encode(SeatRequestMessage{3});
        badSeat.back() = 8; // no slot 8
        CHECK(!ProtocolCodec::decode(std::vector<uint8_t>(badSeat.begin() + 4, badSeat.end()), board, towns, out, error));
        bool threw = false;
        try { ProtocolCodec::encode(SeatRequestMessage{8}); } catch (const std::length_error&) { threw = true; }
        CHECK(threw);
        // passed(): the host is done with a presentation when it started a later one or the
        // same one no longer runs; not before it started it.
        CHECK(ShowState::passed(2, false, 2) && ShowState::passed(3, true, 2) && !ShowState::passed(2, true, 2));
        CHECK(!ShowState::passed(1, false, 2) && !ShowState::passed(0, false, 1));
        // follow(): the client cannot drift when several fall into one state.
        auto f = ShowState::follow(1, true, 0); // the host runs the first: start it as 1
        CHECK(f.start && f.count == 1);
        f = ShowState::follow(3, true, 1); // two at once at the host: show its running 3rd
        CHECK(f.start && f.count == 3);
        f = ShowState::follow(3, false, 1); // the host is done with all: skip, count 3
        CHECK(!f.start && f.count == 3);
        f = ShowState::follow(2, false, 2); // the host has not started the next: start it
        CHECK(f.start && f.count == 3);
        int32_t own = 0; // a client that sees one change for each of five host starts in pairs
        for (int32_t host = 2; host <= 10; host += 2) {
            const auto g2 = ShowState::follow(host, false, own);
            own = g2.start ? g2.count : g2.count;
        }
        CHECK(own == 10);
    }
    // PublicState of every viewer during a game, and the filtered notices.
    {
        std::minstd_rand r(5);
        size_t largest = 0;
        int states = 0, notices = 0;
        std::vector<Notice> produced; // the messages since the last check
        for (int i = 0; i < 600 && g.phase() != Game::Phase::GameOver; ++i) {
            if (g.computerControls() || g.computerTurnRunning()) {
                if (!g.computerAdvance() && !g.computerTurnRunning()) g.runComputerTurn();
            } else if (g.phase() == Game::Phase::Roll) g.roll();
            else if (g.phase() == Game::Phase::Move) g.step(r() % 4 ? Direction::Right : Direction::Left);
            else if (g.yellowCardPending()) g.discardForCard(int(r() % 8));
            else if (g.obstacleQuestion().card >= 0) g.answerObstacle(r() % 2);
            else if (g.phase() == Game::Phase::Arrived) { if (r() % 2) g.buyProperty(int(r() % 4)); g.endTurn(); }
            for (Notice& n : g.takeNotices()) produced.push_back(std::move(n));
            if (i % 11) continue;
            if (produced.size() > kMaxNotices) produced.resize(kMaxNotices);
            for (int viewer = -1; viewer < 3; ++viewer) {
                PublicSnapshotMessage m;
                m.revision = uint64_t(i);
                m.state.emplace(g, viewer);
                const std::vector<uint8_t> frame = ProtocolCodec::encode(m);
                largest = std::max(largest, frame.size());
                Message out;
                CHECK(roundTrip(m, towns, out));
                const PublicSnapshotMessage& back = std::get<PublicSnapshotMessage>(out);
                CHECK(back.revision == uint64_t(i) && text(*back.state) == text(*m.state));
                ++states;
                if (corpus.size() < 40) corpus.push_back(frame);
                NoticesMessage nm{noticesFor(produced, viewer, g.currentPlayer())};
                CHECK(roundTrip(nm, towns, out));
                const std::vector<Notice>& got = std::get<NoticesMessage>(out).notices;
                CHECK(got.size() == nm.notices.size());
                for (size_t k = 0; k < got.size() && k < nm.notices.size(); ++k) {
                    const Notice &x = got[k], &y = nm.notices[k];
                    CHECK(x.text == y.text && x.args.size() == y.args.size() && x.buttons == y.buttons
                          && x.cardPicture == y.cardPicture && x.focusX == y.focusX && x.variant == y.variant
                          && x.picture == y.picture && x.seq == y.seq && x.candidate == y.candidate);
                    for (size_t j = 0; j < x.args.size() && j < y.args.size(); ++j)
                        CHECK(x.args[j].kind == y.args[j].kind && x.args[j].player == y.args[j].player
                              && x.args[j].money == y.args[j].money && x.args[j].text == y.args[j].text);
                    ++notices;
                }
                if (!nm.notices.empty() && corpus.size() < 60) corpus.push_back(ProtocolCodec::encode(nm));
            }
            produced.clear();
        }
        std::printf("states %d, notices %d, largest frame %zu bytes\n", states, notices, largest);
        CHECK(states > 50 && notices > 20 && largest < kMaxFrameBytes);
        // A hostile snapshot: a field beyond the board, a town list of another size.
        PublicSnapshotMessage m;
        m.state.emplace(g, 0);
        const std::vector<uint8_t> frame = ProtocolCodec::encode(m);
        // type 1, revision 8, viewer 4, phase 1, current 4, month 4, year 4, inflation 8,
        // then player 0: status 1, flags 2, field 4.
        const size_t field = 4 + 1 + 8 + 4 + 1 + 4 + 4 + 4 + 8 + 1 + 2;
        for (int32_t bad : {int32_t(board.fields.size()), -2, 0x7fffffff}) {
            std::vector<uint8_t> hostile = frame;
            for (int i = 0; i < 4; ++i) hostile[field + size_t(i)] = uint8_t(uint32_t(bad) >> (8 * i));
            Message out;
            std::string error;
            CHECK(!ProtocolCodec::decode(std::vector<uint8_t>(hostile.begin() + 4, hostile.end()), board, towns, out, error));
        }
        std::vector<uint8_t> fine = frame;
        Message out;
        std::string error;
        CHECK(ProtocolCodec::decode(std::vector<uint8_t>(fine.begin() + 4, fine.end()), board, towns, out, error));
        std::vector<Town> fewer(towns.begin(), towns.end() - 1);
        CHECK(!ProtocolCodec::decode(std::vector<uint8_t>(fine.begin() + 4, fine.end()), board, fewer, out, error));
        Board smaller = board;
        smaller.fields.pop_back(); // the distance table has one entry per field
        CHECK(!ProtocolCodec::decode(std::vector<uint8_t>(fine.begin() + 4, fine.end()), smaller, towns, out, error));
    }
    // Frame lengths: 0 and above the limit end the stream.
    {
        for (uint32_t length : {0u, kMaxFrameBytes + 1}) {
            FrameReader reader;
            const uint8_t bytes[4] = {uint8_t(length), uint8_t(length >> 8), uint8_t(length >> 16), uint8_t(length >> 24)};
            reader.push(bytes, 4);
            bool ok = true;
            CHECK(!reader.next(ok) && !ok && reader.failed());
        }
        Message out;
        std::string error;
        CHECK(!ProtocolCodec::decode({}, board, towns, out, error));
        CHECK(!ProtocolCodec::decode({uint8_t(99)}, board, towns, out, error)); // unknown type
        std::vector<uint8_t> extra = corpus[1];
        extra.push_back(0);
        CHECK(!ProtocolCodec::decode(std::vector<uint8_t>(extra.begin() + 4, extra.end()), board, towns, out, error));
    }
    // Fuzz: mutated, cut and extended frames and random bodies are refused or decode to
    // valid values (the fields' bounds), and never crash.
    {
        std::mt19937 r(12345);
        int accepted = 0, refused = 0;
        for (int round = 0; round < 40000; ++round) {
            std::vector<uint8_t> body;
            if (round % 10 == 0) {
                body.resize(r() % 200 + 1);
                for (uint8_t& b : body) b = uint8_t(r());
            } else {
                const std::vector<uint8_t>& f = corpus[r() % corpus.size()];
                body.assign(f.begin() + 4, f.end());
                const int flips = int(r() % 4) + 1;
                for (int k = 0; k < flips; ++k) body[r() % body.size()] ^= uint8_t(1u << (r() % 8));
                if (r() % 5 == 0) body.resize(r() % body.size() + 1);
                if (r() % 7 == 0) body.push_back(uint8_t(r()));
            }
            Message out;
            std::string error;
            if (ProtocolCodec::decode(body, board, towns, out, error)) {
                ++accepted;
                if (const auto* s = std::get_if<PublicSnapshotMessage>(&out)) {
                    CHECK(s->state && s->state->currentPlayer() >= -1 && s->state->currentPlayer() < kPlayerSlots);
                    for (int p = 0; p < kPlayerSlots; ++p) CHECK(s->state->handCount(p) >= 0 && s->state->handCount(p) <= 8);
                }
                if (const auto* h = std::get_if<HelloMessage>(&out)) CHECK(validUtf8(h->name) && h->name.size() <= kMaxNameBytes);
                if (const auto* c = std::get_if<CommandMessage>(&out))
                    CHECK(int(c->command.kind) < kCommandKinds && c->command.slot >= -1 && c->command.slot < kPlayerSlots);
            } else {
                ++refused;
                CHECK(!error.empty());
            }
        }
        std::printf("fuzz: %d decoded, %d refused\n", accepted, refused);
        CHECK(refused > accepted);
        // A stream of random bytes through the frame reader.
        FrameReader reader;
        for (int k = 0; k < 2000 && !reader.failed(); ++k) {
            const uint8_t b = uint8_t(r());
            reader.push(&b, 1);
            bool ok = true;
            while (auto body = reader.next(ok)) {
                Message out;
                std::string error;
                ProtocolCodec::decode(*body, *theBoard, towns, out, error);
            }
        }
    }

    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
