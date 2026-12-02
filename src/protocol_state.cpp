// SPDX-License-Identifier: GPL-3.0-only
// The wire form of a viewer's PublicState and of a message (stage B1).
#include "protocol.hpp"

#include "protocol_wire.hpp"
#include "worldmap.hpp"

namespace dtvr {

namespace {

constexpr int64_t kInt = 0x7fffffff;
constexpr double kMoney = 1e15; // far beyond any amount (save.cpp keeps the same kind of bound)
constexpr size_t kMaxFields = 4096, kMaxTowns = 1024, kMaxArgs = 8, kMaxText = 256;
constexpr int P = kPlayerSlots - 1;
constexpr int kCellMax = WorldMap::kSize - 1; // europe.map: 256 x 256 cells

} // namespace

void ProtocolCodec::writeState(std::vector<uint8_t>& o, const PublicState& s) {
    using namespace wire;
    i32(o, s.viewer_);
    u8(o, uint8_t(s.phase_));
    i32(o, s.current_);
    i32(o, s.calendar_.month);
    i32(o, s.calendar_.year);
    f64(o, s.calendar_.inflation);
    for (const PlayerSlot& p : s.players_) {
        u8(o, p.status);
        u16(o, p.flags);
        i32(o, p.field);
    }
    for (const std::string& n : s.names_) str(o, n, kMaxNameBytes);
    for (int v : {s.origin_, s.destination_, s.remaining_, s.allowance_, s.stepsTaken_}) i32(o, v);
    u8(o, s.moveComplete_);
    u32(o, uint32_t(s.distances_.size()));
    for (uint16_t d : s.distances_) u16(o, d);
    u16(o, s.routeMask_);
    i32(o, s.drago_.holder);
    i32(o, s.drago_.form);
    const Economy& e = s.economy_;
    u32(o, uint32_t(e.townCount()));
    for (size_t t = 0; t < e.townCount(); ++t) {
        const TownState& ts = e.town(int(t));
        u8(o, ts.wholeOwner);
        for (const PropertyState& p : ts.entries) {
            u8(o, p.owner);
            f64(o, p.burden);
            u8(o, p.landlord);
            u8(o, p.monthsLeft);
        }
    }
    for (size_t p = 0; p < size_t(kPlayerSlots); ++p) {
        const PlayerMoney& m = e.money(int(p));
        for (double v : {m.cash, m.monthFlow, m.creditDebt, m.monthlyIncome, m.propertyValue}) f64(o, v);
        i32(o, m.yearRent);
        i32(o, m.yearFlow);
        size_t used = m.worth.size();
        while (used > 0 && m.worth[used - 1] == 0) --used;
        u32(o, uint32_t(used));
        for (size_t y = 0; y < used; ++y) i32(o, m.worth[y]);
    }
    u32(o, uint32_t(s.ranking_.size()));
    for (int r : s.ranking_) i32(o, r);
    i32(o, s.propertyMode_);
    u8(o, s.yellowPending_);
    u8(o, s.nailsInWater_);
    u8(o, s.eastOpen_);
    for (int c : s.handCounts_) u8(o, uint8_t(c));
    for (const Hand& h : s.hands_) // every hand (protocol 9)
        for (uint8_t slot : h) u8(o, slot);
    for (const auto& types : s.types_)
        for (int t : types) i32(o, t);
    u32(o, uint32_t(s.shopOffers_.size()));
    for (const CardOffer& c : s.shopOffers_) {
        i32(o, c.position);
        i32(o, c.type);
    }
    i32(o, s.question_.card);
    u8(o, uint8_t(s.question_.direction));
    u8(o, uint8_t(s.offer_));
    for (const Obstacle& ob : s.obstacles_.slots()) {
        u16(o, ob.type);
        for (int v : {ob.duration, ob.x, ob.y, ob.field, ob.dir, ob.player}) i32(o, v);
        f64(o, ob.amount);
    }
}

bool ProtocolCodec::readState(const uint8_t*& p, const uint8_t* end, const Board& board, PublicState& s) {
    wire::Reader r(p, end);
    // Indices the views use directly: fields of the board, towns, map cells, card types.
    const int64_t F = int64_t(board.fields.size()) - 1;
    uint8_t phase = 0;
    bool ok = r.i32(s.viewer_, -1, P) && r.u8(phase) && phase <= uint8_t(GamePhase::Statement)
              && r.i32(s.current_, -1, P) && r.i32(s.calendar_.month, 0, kInt) && r.i32(s.calendar_.year, 0, kInt)
              && r.f64(s.calendar_.inflation, kMoney);
    s.phase_ = GamePhase(phase);
    s.players_.assign(size_t(kPlayerSlots), PlayerSlot{});
    for (PlayerSlot& pl : s.players_) ok = ok && r.u8(pl.status) && pl.status <= 2 && r.u16(pl.flags) && r.i32(pl.field, -1, F);
    for (std::string& n : s.names_) ok = ok && r.str(n, kMaxNameBytes) && validUtf8(n);
    ok = ok && r.i32(s.origin_, -1, F) && r.i32(s.destination_, -1, F) && r.i32(s.remaining_, 0, 1 << 16)
         && r.i32(s.allowance_, -1, 1 << 16) && r.i32(s.stepsTaken_, 0, 1 << 16) && r.flag(s.moveComplete_);
    size_t n = 0;
    ok = ok && r.count(n, kMaxFields) && (n == 0 || n == board.fields.size()); // DS:22: one per field
    if (ok) s.distances_.assign(n, 0);
    for (uint16_t& d : s.distances_) ok = ok && r.u16(d);
    ok = ok && r.u16(s.routeMask_) && r.i32(s.drago_.holder, -1, P) && r.i32(s.drago_.form, 0, 2);
    s.drago_.countdown = 0;
    std::vector<TownState> towns;
    ok = ok && r.count(n, kMaxTowns) && n == s.economy_.townCount();
    if (ok) towns.resize(n);
    auto owner = [&](uint8_t& v) { return r.u8(v) && (v == kNoOwner || v <= P); };
    for (TownState& ts : towns) {
        ok = ok && owner(ts.wholeOwner);
        for (PropertyState& e : ts.entries)
            ok = ok && owner(e.owner) && r.f64(e.burden, kMoney) && owner(e.landlord) && r.u8(e.monthsLeft);
    }
    std::vector<PlayerMoney> money(static_cast<size_t>(kPlayerSlots));
    for (PlayerMoney& m : money) {
        ok = ok && r.f64(m.cash, kMoney) && r.f64(m.monthFlow, kMoney) && r.f64(m.creditDebt, kMoney)
             && r.f64(m.monthlyIncome, kMoney) && r.f64(m.propertyValue, kMoney) && r.i32(m.yearRent, -kInt - 1, kInt)
             && r.i32(m.yearFlow, -kInt - 1, kInt) && r.count(n, size_t(kWorthYears));
        for (size_t y = 0; ok && y < n; ++y) ok = r.i32(m.worth[y], -kInt - 1, kInt);
    }
    ok = ok && s.economy_.restore(towns, money) && r.count(n, size_t(kPlayerSlots));
    if (ok) s.ranking_.assign(n, 0);
    for (int& rank : s.ranking_) ok = ok && r.i32(rank, 0, P);
    ok = ok && r.i32(s.propertyMode_, 0, 0xFF) && (s.propertyMode_ == 0xFF || s.propertyMode_ <= kCardTypes)
         && r.flag(s.yellowPending_) && r.flag(s.nailsInWater_) && r.flag(s.eastOpen_);
    for (int& c : s.handCounts_) ok = ok && r.small(c, 0, 8);
    for (Hand& h : s.hands_)
        for (uint8_t& slot : h) ok = ok && r.u8(slot);
    for (auto& types : s.types_)
        for (int& t : types) ok = ok && r.i32(t, -1, kCardTypes - 1);
    ok = ok && r.count(n, 64);
    if (ok) s.shopOffers_.assign(n, CardOffer{0, 0});
    for (CardOffer& c : s.shopOffers_) ok = ok && r.i32(c.position, 0, kInt) && r.i32(c.type, 0, kCardTypes - 1);
    uint8_t direction = 0, offer = 0;
    ok = ok && r.i32(s.question_.card, -1, kCardTypes - 1) && r.u8(direction) && direction <= 4 && r.u8(offer)
         && offer <= uint8_t(EventKind::FootballClub);
    s.question_.direction = Direction(direction);
    s.offer_ = EventKind(offer);
    std::array<Obstacle, ObstacleTable::kSlots> slots{};
    for (Obstacle& ob : slots)
        ok = ok && r.u16(ob.type) && r.i32(ob.duration, -kInt, kInt) && r.i32(ob.x, 0, kCellMax)
             && r.i32(ob.y, 0, kCellMax) && r.i32(ob.field, -1, F) && r.i32(ob.dir, 0, 4) && r.i32(ob.player, -1, P)
             && r.f64(ob.amount, kMoney);
    if (ok) s.obstacles_.restore(slots);
    return ok;
}

void ProtocolCodec::writeNotice(std::vector<uint8_t>& o, const Notice& n) {
    using namespace wire;
    i32(o, n.text);
    if (n.args.size() > kMaxArgs) throw std::length_error("protocol: too many arguments");
    u8(o, uint8_t(n.args.size()));
    for (const NoticeArg& a : n.args) {
        u8(o, uint8_t(a.kind));
        i32(o, a.player);
        f64(o, a.money);
        str(o, a.text, kMaxText);
    }
    for (int v : {n.buttons, n.cardPicture, n.focusX, n.focusY, n.variant}) i32(o, v);
    u8(o, uint8_t(n.picture));
    for (int v : {n.seq, n.candidate, n.started, n.actor}) i32(o, v); // actor: protocol 9
}

bool ProtocolCodec::readNotice(const uint8_t*& p, const uint8_t* end, Notice& n) {
    wire::Reader r(p, end);
    uint8_t args = 0;
    bool ok = r.i32(n.text, 0, kInt) && r.u8(args) && args <= kMaxArgs;
    if (ok) n.args.resize(args);
    for (NoticeArg& a : n.args) {
        uint8_t kind = 0;
        ok = ok && r.u8(kind) && kind <= uint8_t(NoticeArg::Kind::Text) && r.i32(a.player, -1, P)
             && r.f64(a.money, kMoney) && r.str(a.text, kMaxText) && validUtf8(a.text);
        a.kind = NoticeArg::Kind(kind);
    }
    uint8_t picture = 0;
    ok = ok && r.i32(n.buttons, 0, 4) && r.i32(n.cardPicture, -1, kCardTypes - 1) && r.i32(n.focusX, -1, kCellMax)
         && r.i32(n.focusY, -1, kCellMax) && r.i32(n.variant, 0, 63) && r.u8(picture)
         && picture <= uint8_t(Notice::Picture::Football) && r.i32(n.seq, -kInt, kInt) && r.i32(n.candidate, -1, P)
         && r.i32(n.started, -1, P) && r.i32(n.actor, -1, P);
    n.picture = Notice::Picture(picture);
    return ok;
}

} // namespace dtvr
