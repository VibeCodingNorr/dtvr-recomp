// SPDX-License-Identifier: GPL-3.0-only
#include "save.hpp"

#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <sstream>

#include <fcntl.h>
#include <unistd.h>

namespace dtvr {
namespace {

constexpr const char* kMagic = "DTVR-RECOMP-SAVE";
constexpr const char* kLegacyMagic = "DTVR-RECOMB-SAVE"; // the project's former name; read only

void fnv(uint64_t& h, uint64_t v, int bytes) {
    for (int i = 0; i < bytes; ++i) {
        h ^= (v >> (8 * i)) & 0xFF;
        h *= 0x100000001B3ull;
    }
}

// Doubles as hexadecimal floating point: exact round trip.
std::string hexDouble(double v) {
    char buffer[64];
    std::snprintf(buffer, sizeof buffer, "%a", v);
    return buffer;
}

// Amounts of money in a save (cash, burdens, the west value, investments): far beyond any
// game, but small enough that every later conversion (ftol, sums) stays defined.
constexpr double kMoneyLimit = 1e15;
// The inflation factor grows by at most 5 % a year (inflateYear); 1e6 is never reached.
constexpr double kInflationLimit = 1e6;
// Real saves are about 23 KB.
constexpr std::streamoff kMaxSaveBytes = 1 << 20;

// strtod also accepts "nan", "inf" and 1e300: only finite values inside [lo, hi] pass.
bool parseDouble(const std::string& token, double& out, double lo, double hi) {
    char* end = nullptr;
    out = std::strtod(token.c_str(), &end);
    return end && *end == '\0' && !token.empty() && std::isfinite(out) && out >= lo && out <= hi;
}

// Format 10: a name as hexadecimal UTF-8 bytes (names may hold spaces).
std::string hexText(const std::string& text) {
    static const char* const hex = "0123456789abcdef";
    std::string out;
    for (unsigned char c : text) {
        out += hex[c >> 4];
        out += hex[c & 15];
    }
    return out;
}

// The text of `hex`, valid UTF-8 without control characters, at most `maxBytes` bytes and
// `maxChars` characters; false otherwise.
bool textOfHex(const std::string& hex, std::string& out, size_t maxBytes, size_t maxChars) {
    out.clear();
    if (hex.empty() || hex.size() % 2 || hex.size() > 2 * maxBytes) return false;
    const auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
    for (size_t i = 0; i < hex.size(); i += 2) {
        const int hi = digit(hex[i]), lo = digit(hex[i + 1]);
        if (hi < 0 || lo < 0) return false;
        out += char(hi * 16 + lo);
    }
    size_t chars = 0;
    for (size_t i = 0; i < out.size(); ++chars) { // UTF-8, shortest forms, no surrogates, no controls
        const unsigned char c = static_cast<unsigned char>(out[i]);
        const size_t n = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 0;
        if (n == 0 || i + n > out.size()) return false;
        uint32_t cp = n == 1 ? c : n == 2 ? (c & 0x1F) : n == 3 ? (c & 0x0F) : (c & 0x07);
        for (size_t k = 1; k < n; ++k) {
            const unsigned char d = static_cast<unsigned char>(out[i + k]);
            if ((d & 0xC0) != 0x80) return false;
            cp = cp << 6 | (d & 0x3F);
        }
        static const uint32_t lowest[5] = {0, 0, 0x80, 0x800, 0x10000};
        if (cp < lowest[n] || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF) || cp < 0x20 || cp == 0x7F
            || (cp >= 0x80 && cp <= 0x9F))
            return false;
        i += n;
    }
    return chars <= maxChars;
}

// Reads whitespace-separated integers / doubles from one record.
class Record {
public:
    explicit Record(const std::string& rest) : in_(rest) {}
    bool integer(long long& v, long long lo, long long hi) {
        std::string t;
        if (!(in_ >> t)) return ok_ = false;
        char* end = nullptr;
        v = std::strtoll(t.c_str(), &end, 10);
        if (!end || *end || v < lo || v > hi) ok_ = false;
        return ok_;
    }
    // The value must lie in [lo, hi] and fit T: nothing is narrowed silently.
    template <typename T> bool get(T& out, long long lo, long long hi) {
        long long v = 0;
        if (!integer(v, lo, hi)) return false;
        using L = std::numeric_limits<T>;
        if (v < (long long)L::min() || (v > 0 && (unsigned long long)v > (unsigned long long)L::max())) return ok_ = false;
        out = T(v);
        return true;
    }
    bool real(double& v, double lo = -kMoneyLimit, double hi = kMoneyLimit) {
        std::string t;
        if (!(in_ >> t) || !parseDouble(t, v, lo, hi)) ok_ = false;
        return ok_;
    }
    bool more() {
        in_ >> std::ws;
        return !in_.eof();
    }
    bool done() { return ok_ && !more(); }

private:
    std::istringstream in_;
    bool ok_ = true;
};

} // namespace

uint64_t dataFingerprint(const Board& board, const std::vector<Town>& towns) {
    uint64_t h = 0xCBF29CE484222325ull;
    fnv(h, board.fields.size(), 4);
    for (const Field& f : board.fields) {
        fnv(h, f.x, 1);
        fnv(h, f.y, 1);
        for (int16_t n : f.next) fnv(h, uint16_t(n), 2);
        fnv(h, f.kind, 2);
        fnv(h, f.flags, 2);
    }
    fnv(h, towns.size(), 4);
    for (const Town& t : towns) {
        fnv(h, t.x, 2);
        fnv(h, t.y, 2);
        for (char c : t.name) fnv(h, uint8_t(c), 1);
        for (const TownEntry& e : t.entries) {
            for (char c : e.name) fnv(h, uint8_t(c), 1);
            fnv(h, e.value, 4);
            for (uint16_t w : e.words) fnv(h, w, 2);
        }
    }
    return h;
}

std::string SaveCodec::encode(const Game& g) {
    std::ostringstream o;
    o << kMagic << ' ' << kSaveFormat << '\n';
    o << "edition " << editionProfile(g.edition_).id << '\n'; // format 8, before the data check
    o << "rules " << kRulesRevision << '\n';
    char fp[32];
    std::snprintf(fp, sizeof fp, "%016llx", static_cast<unsigned long long>(dataFingerprint(g.board_, g.towns_)));
    o << "data " << fp << '\n';
    o << "rng " << g.rng_.state() << '\n';
    for (int p = 0; p < kPlayerSlots; ++p) {
        const PlayerSlot& s = g.players_[size_t(p)];
        o << "player " << p << ' ' << int(s.status) << ' ' << s.flags << ' ' << s.field << '\n';
    }
    for (size_t t = 0; t < g.economy_.townCount(); ++t) {
        const TownState& ts = g.economy_.town(int(t));
        o << "town " << t << ' ' << int(ts.wholeOwner);
        for (const PropertyState& e : ts.entries)
            o << ' ' << int(e.owner) << ' ' << hexDouble(e.burden) << ' ' << int(e.landlord) << ' ' << int(e.monthsLeft);
        o << '\n';
    }
    for (size_t p = 0; p < g.economy_.playerCount(); ++p) {
        const PlayerMoney& m = g.economy_.money(int(p));
        o << "money " << p << ' ' << hexDouble(m.cash) << ' ' << hexDouble(m.creditDebt) << ' '
          << hexDouble(m.monthlyIncome) << ' ' << hexDouble(m.propertyValue) << '\n';
    }
    for (size_t p = 0; p < g.economy_.playerCount(); ++p) { // format 6: +0x66 and +0x6A
        const PlayerMoney& m = g.economy_.money(int(p));
        size_t count = m.worth.size();
        while (count > 0 && m.worth[count - 1] == 0) --count;
        o << "worth " << p << ' ' << m.yearRent << ' ' << count;
        for (size_t i = 0; i < count; ++i) o << ' ' << m.worth[i];
        o << '\n';
    }
    for (size_t p = 0; p < g.economy_.playerCount(); ++p) { // format 7: +0x4A and +0x62
        const PlayerMoney& m = g.economy_.money(int(p));
        o << "flow " << p << ' ' << hexDouble(m.monthFlow) << ' ' << m.yearFlow << '\n';
    }
    o << "drago " << g.drago_.holder << ' ' << g.drago_.form << ' ' << g.drago_.countdown << '\n';
    o << "events " << g.events_.turns << ' ' << g.events_.countdown << ' ' << g.events_.hold << '\n';
    o << "places " << g.places_.nessie << ' ' << g.places_.quake << ' ' << g.places_.volcano << ' '
      << g.places_.rockfall << '\n';
    const auto& slots = g.obstacles_.slots();
    for (size_t i = 0; i < slots.size(); ++i) {
        const Obstacle& ob = slots[i];
        if (!ob.type) continue;
        o << "obstacle " << i << ' ' << ob.type << ' ' << ob.duration << ' ' << ob.x << ' ' << ob.y << ' '
          << ob.field << ' ' << ob.dir << ' ' << ob.player << ' ' << hexDouble(ob.amount) << '\n';
    }
    o << "state " << int(g.randomEvents_) << ' ' << int(g.offer_) << ' ' << g.eventPlayer_ << ' '
      << int(g.doubleNext_) << ' ' << g.propertyMode_ << ' ' << int(g.eastOpen_) << ' '
      << int(g.yellowPending_) << ' ' << g.loadedSeason_ << ' ' << hexDouble(g.westValue_) << '\n';
    o << "facing";
    for (int d : g.lastDirection_) o << ' ' << d;
    o << '\n';
    o << "deck " << g.deck_.pointer() << ' ' << g.deck_.returnPointer();
    for (uint8_t s : g.deck_.order()) o << ' ' << int(s);
    o << '\n';
    for (int p = 0; p < kPlayerSlots; ++p) {
        o << "hand " << p;
        for (uint8_t s : g.hands_[size_t(p)]) o << ' ' << int(s);
        o << '\n';
    }
    o << "calendar " << g.calendar_.month << ' ' << g.calendar_.year << ' ' << hexDouble(g.calendar_.inflation) << '\n';
    o << "counter " << g.counter_.allowance();
    for (Direction d : g.counter_.history()) o << ' ' << int(d);
    o << '\n';
    o << "risiko " << g.risiko_.level << ' ' << g.risiko_.light << ' ' << g.risiko_.ticks << ' ' << g.risiko_.steps
      << '\n';
    o << "demo " << int(g.demoEnd_) << '\n';
    o << "extensions " << int(g.computerExtraCards_) << '\n';
    o << "stages " << g.totalStages_ << '\n';
    o << "colorcycle " << int(g.colorcycle_) << '\n';
    for (int p = 0; p < kPlayerSlots; ++p) { // format 10: the names, as rally.exe saves them
        if (!g.names_[size_t(p)].empty()) o << "name " << p << ' ' << hexText(g.names_[size_t(p)]) << '\n';
        if (!g.networkSeats_[size_t(p)].empty()) o << "network " << p << ' ' << hexText(g.networkSeats_[size_t(p)]) << '\n';
    }
    o << "turn " << int(g.phase_) << ' ' << g.current_ << ' ' << g.origin_ << ' ' << g.destination_ << ' '
      << g.remaining_ << '\n';
    o << "end\n";
    return o.str();
}

std::string SaveCodec::editionOf(const std::string& text) {
    std::istringstream in(text);
    std::string line, magic;
    int format = 0;
    if (!std::getline(in, line)) return {};
    std::istringstream head(line);
    if (!(head >> magic >> format) || (magic != kMagic && magic != kLegacyMagic) || format < 1 || format > kSaveFormat) return {};
    if (format < 8) return editionProfile(Edition::GermanRetail).id;
    while (std::getline(in, line)) {
        if (line == "end") break;
        if (line.rfind("edition ", 0) == 0) return line.substr(8);
    }
    return {};
}

bool SaveCodec::decode(Game& g, const std::string& text, std::string& error, Random random) {
    const long long fields = (long long)g.board_.fields.size();
    std::istringstream in(text);
    std::string line;
    int version = 0;
    auto fail = [&](const std::string& why) { error = why; return false; };
    if (!std::getline(in, line)) return fail("leere Datei");
    {
        std::istringstream head(line);
        std::string magic;
        int format = 0;
        if (!(head >> magic >> format) || (magic != kMagic && magic != kLegacyMagic)) return fail("kein DTVR-Recomp-Spielstand");
        if (format < 1 || format > kSaveFormat)
            return fail("Spielstandformat " + std::to_string(format) + " wird nicht unterstuetzt");
        version = format;
    }
    // Formats before 8 have no edition record: only the German edition wrote them.
    const EditionProfile& own = editionProfile(g.edition_);
    auto otherEdition = [&](const std::string& id) {
        const EditionProfile* theirs = nullptr;
        for (const auto& profile : editionProfiles())
            if (id == profile.id) theirs = &profile;
        return fail("Dieser Spielstand gehört zu einer anderen Ausgabe ("
                    + (theirs ? std::string(theirs->name) : "unbekannt: " + id)
                    + ") und lässt sich mit diesen Originaldaten (" + own.name + ") nicht laden");
    };
    if (version < 8 && g.edition_ != Edition::GermanRetail) return otherEdition("de-retail");
    // Everything is parsed into copies first and applied only when complete.
    uint32_t rng = 0;
    std::vector<PlayerSlot> players(kPlayerSlots);
    std::vector<TownState> towns(g.economy_.townCount());
    std::vector<PlayerMoney> money(g.economy_.playerCount());
    DragoState drago;
    EventClock events;
    EventPlaces places;
    std::array<Obstacle, ObstacleTable::kSlots> obstacles{};
    int randomEvents = 1, offer = 0, eventPlayer = 0, doubleNext = 0, propertyMode = 0xFF, eastOpen = 0;
    int yellow = 0, season = 0;
    double west = 0;
    std::array<int, 8> facing{};
    int deckPointer = 0, deckReturn = 0;
    std::vector<uint8_t> order;
    std::vector<Hand> hands(kPlayerSlots, emptyHand());
    Calendar calendar;
    int allowance = 0;
    std::vector<Direction> history;
    int phase = 0, current = 0, origin = -1, destination = -1, remaining = 0;
    Game::RisikoState risiko;
    int demoEnd = 0;
    int extraCards = 0; // format 5: recomp extensions (0 in older saves)
    int totalStages = -1;
    int colorcycle = 1; // format 9: [Setup] Colorcycle (on in older saves)
    std::array<std::string, kPlayerSlots> networkSeats; // format 10: none in older saves
    std::array<std::string, kPlayerSlots> names;        // format 10: the names (older: unchanged)
    std::array<bool, kPlayerSlots> named{};
    std::map<std::string, int> seen;
    bool ended = false;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        const size_t space = line.find(' ');
        const std::string key = line.substr(0, space);
        Record r(space == std::string::npos ? "" : line.substr(space + 1));
        ++seen[key];
        bool ok = true;
        if (key == "end") { ended = true; break; }
        else if (key == "edition") {
            const std::string id = space == std::string::npos ? "" : line.substr(space + 1);
            if (version < 8) return fail("Eintrag 'edition' erst ab Format 8");
            if (seen[key] != 1) return fail("Eintrag 'edition' ist doppelt");
            if (id != own.id) return otherEdition(id);
            continue;
        } else if (key == "rules") {
            int rules = 0;
            ok = r.get(rules, 0, 1 << 30);
            if (ok && rules > kRulesRevision) return fail("Spielstand aus neuerer Regelversion " + std::to_string(rules));
        } else if (key == "data") {
            std::string rest = line.substr(space + 1);
            char fp[32];
            std::snprintf(fp, sizeof fp, "%016llx", static_cast<unsigned long long>(dataFingerprint(g.board_, g.towns_)));
            if (rest != fp) return fail("Spielstand passt nicht zu diesen Originaldaten");
            continue;
        } else if (key == "rng") ok = r.get(rng, 0, 0xFFFFFFFFll);
        else if (key == "player") {
            int p = 0;
            ok = r.get(p, 0, kPlayerSlots - 1) && r.get(players[size_t(p)].status, 0, 2)
                 && r.get(players[size_t(p)].flags, 0, 0xFFFF) && r.get(players[size_t(p)].field, -1, fields - 1);
        } else if (key == "town") {
            long long t = 0;
            ok = r.integer(t, 0, (long long)towns.size() - 1);
            if (ok) {
                TownState& ts = towns[size_t(t)];
                ok = r.get(ts.wholeOwner, 0, 0xFF);
                for (PropertyState& e : ts.entries)
                    ok = ok && r.get(e.owner, 0, 0xFF) && r.real(e.burden) && r.get(e.landlord, 0, 0xFF)
                         && r.get(e.monthsLeft, 0, 0xFF);
            }
        } else if (key == "money") {
            long long p = 0;
            ok = r.integer(p, 0, (long long)money.size() - 1);
            if (ok) {
                PlayerMoney& m = money[size_t(p)];
                ok = r.real(m.cash) && r.real(m.creditDebt) && r.real(m.monthlyIncome) && r.real(m.propertyValue);
            }
        } else if (key == "worth") {
            long long p = 0, count = 0;
            ok = r.integer(p, 0, (long long)money.size() - 1);
            if (ok) {
                PlayerMoney& m = money[size_t(p)];
                ok = r.get(m.yearRent, INT32_MIN, INT32_MAX) && r.integer(count, 0, kWorthYears);
                for (long long i = 0; ok && i < count; ++i) ok = r.get(m.worth[size_t(i)], INT32_MIN, INT32_MAX);
            }
        } else if (key == "flow") {
            long long p = 0;
            ok = r.integer(p, 0, (long long)money.size() - 1);
            if (ok) {
                PlayerMoney& m = money[size_t(p)];
                ok = r.real(m.monthFlow) && r.get(m.yearFlow, INT32_MIN, INT32_MAX);
            }
        } else if (key == "drago") ok = r.get(drago.holder, -1, kPlayerSlots - 1) && r.get(drago.form, 0, 2)
                                       && r.get(drago.countdown, -1000000, 1000000);
        else if (key == "events") ok = r.get(events.turns, 0, INT32_MAX) && r.get(events.countdown, -1000000, 1000000)
                                       && r.get(events.hold, -1000000, 1000000);
        else if (key == "places") ok = r.get(places.nessie, 0, 1000) && r.get(places.quake, 0, 1000)
                                       && r.get(places.volcano, 0, 1000) && r.get(places.rockfall, 0, 1000);
        else if (key == "obstacle") {
            int i = 0;
            ok = r.get(i, 0, ObstacleTable::kSlots - 1);
            if (ok) {
                Obstacle& ob = obstacles[size_t(i)];
                // Cells lie on the 256 x 256 map (WorldMap::kSize).
                ok = r.get(ob.type, 1, 0xFFFF) && r.get(ob.duration, -1000000, 1000000) && r.get(ob.x, 0, 255)
                     && r.get(ob.y, 0, 255) && r.get(ob.field, -1, fields - 1) && r.get(ob.dir, 0, 4)
                     && r.get(ob.player, -1, kPlayerSlots - 1) && r.real(ob.amount);
            }
        } else if (key == "state") {
            ok = r.get(randomEvents, 0, 1) && r.get(offer, 0, int(EventKind::FootballClub))
                 && r.get(eventPlayer, 0, kPlayerSlots - 1) && r.get(doubleNext, 0, 1) && r.get(propertyMode, 0, 0xFF)
                 && r.get(eastOpen, 0, 1) && r.get(yellow, 0, 1) && r.get(season, 0, 3) && r.real(west);
        } else if (key == "facing") {
            for (int& d : facing) ok = ok && r.get(d, 1, 4);
        } else if (key == "deck") {
            const long long n = g.deck_.size();
            ok = r.get(deckPointer, 0, n - 1) && r.get(deckReturn, 0, n - 1);
            order.assign(size_t(n), Deck::kTaken);
            for (uint8_t& s : order) ok = ok && r.get(s, 0, 0xFF);
        } else if (key == "hand") {
            int p = 0;
            ok = r.get(p, 0, kPlayerSlots - 1);
            for (uint8_t& s : hands[size_t(p)]) ok = ok && r.get(s, 0, 0xFF);
        } else if (key == "calendar") ok = r.get(calendar.month, 0, 1 << 24) && r.get(calendar.year, 0, 1 << 24)
                                         && r.real(calendar.inflation, 0.0, kInflationLimit) && calendar.inflation > 0;
        else if (key == "counter") {
            ok = r.get(allowance, 0, 1000);
            long long d = 0;
            history.clear();
            while (ok && r.more()) {
                ok = r.integer(d, 1, 4);
                history.push_back(Direction(d));
            }
        } else if (key == "risiko") {
            ok = r.get(risiko.level, 0, 4) && r.get(risiko.light, 0, 4) && r.get(risiko.ticks, 0, 1000)
                 && r.get(risiko.steps, 0, 1000);
        } else if (key == "demo") {
            ok = r.get(demoEnd, 0, 1);
        } else if (key == "extensions") {
            ok = r.get(extraCards, 0, 1);
        } else if (key == "stages") {
            ok = r.get(totalStages, 0, 1 << 20);
        } else if (key == "colorcycle") {
            if (version < 9) return fail("Eintrag 'colorcycle' erst ab Format 9");
            ok = r.get(colorcycle, 0, 1);
        } else if (key == "network" || key == "name") {
            if (version < 10) return fail("Eintrag '" + key + "' erst ab Format 10");
            const bool network = key == "network";
            int slot = 0;
            const std::string rest = space == std::string::npos ? "" : line.substr(space + 1);
            const size_t gap = rest.find(' ');
            Record head(rest.substr(0, gap));
            const std::string hex = gap == std::string::npos ? "" : rest.substr(gap + 1);
            std::string text;
            // A network player's name: the protocol's bound (64 bytes); a driver's name: PLAYER's
            // 18 characters (GetWindowText(..., 0x13), seg1:0BB7) in at most 4 bytes each.
            ok = head.get(slot, 0, kPlayerSlots - 1) && head.done()
                 && textOfHex(hex, text, network ? 64 : 4 * 18, network ? 64 : 18)
                 && (network ? networkSeats[size_t(slot)].empty() : !named[size_t(slot)]);
            if (!ok) return fail("fehlerhafter Eintrag '" + key + "'");
            if (network) networkSeats[size_t(slot)] = text;
            else {
                names[size_t(slot)] = text;
                named[size_t(slot)] = true;
            }
            continue;
        } else if (key == "turn") {
            ok = r.get(phase, 0, int(Game::Phase::Risiko)) && r.get(current, 0, kPlayerSlots - 1)
                 && r.get(origin, -1, fields - 1) && r.get(destination, -1, fields - 1) && r.get(remaining, 0, 1 << 20);
        } else return fail("unbekannter Eintrag '" + key + "'");
        if (!ok || !r.done()) return fail("fehlerhafter Eintrag '" + key + "'");
    }
    if (!ended) return fail("Spielstand unvollstaendig");
    if (version >= 8 && seen["edition"] != 1) return fail("Eintrag 'edition' fehlt");
    for (const char* k : {"rules", "data", "rng", "drago", "events", "places", "state", "facing", "deck", "calendar",
                          "counter", "turn"})
        if (seen[k] != 1) return fail(std::string("Eintrag '") + k + "' fehlt oder ist doppelt");
    if (version >= 2 && seen["risiko"] != 1) return fail("Eintrag 'risiko' fehlt oder ist doppelt");
    if (version >= 3 && seen["demo"] != 1) return fail("Eintrag 'demo' fehlt oder ist doppelt");
    if (version >= 4 && seen["stages"] != 1) return fail("Eintrag 'stages' fehlt oder ist doppelt");
    if (version >= 9 && seen["colorcycle"] != 1) return fail("Eintrag 'colorcycle' fehlt oder ist doppelt");
    for (int p = 0; p < kPlayerSlots; ++p) // a network player's slot is one in play
        if (!networkSeats[size_t(p)].empty() && players[size_t(p)].status == 0)
            return fail("Eintrag 'network' fuer einen freien Platz");
    if (version >= 5 && seen["extensions"] != 1) return fail("Eintrag 'extensions' fehlt oder ist doppelt");
    if (version >= 6 ? seen["worth"] != int(money.size()) : seen["worth"] != 0)
        return fail("Eintraege 'worth' unvollstaendig");
    if (version >= 7 ? seen["flow"] != int(money.size()) : seen["flow"] != 0)
        return fail("Eintraege 'flow' unvollstaendig");
    if ((Game::Phase(phase) == Game::Phase::Risiko) != (risiko.level != 0)) return fail("Risiko-Zustand passt nicht zur Phase");
    if (seen["player"] != kPlayerSlots || seen["hand"] != kPlayerSlots || seen["town"] != int(towns.size())
        || seen["money"] != int(money.size()))
        return fail("Spieler-, Hand-, Stadt- oder Geldeintraege unvollstaendig");
    if (!players[size_t(current)].status) return fail("aktueller Spieler ist nicht im Spiel");
    // Indexes read from the save: a player in play stands on a field (the moves, the
    // computer and the map index board fields with it); owners are players or free.
    for (const PlayerSlot& p : players)
        if (p.status != 0 && (p.field < 0 || p.field >= fields)) return fail("Spieler im Spiel ohne Feld");
    auto ownerOk = [&](uint8_t o) { return o == kNoOwner || o < money.size(); };
    for (const TownState& ts : towns) {
        if (!ownerOk(ts.wholeOwner)) return fail("ungueltiger Stadtbesitzer");
        for (const PropertyState& e : ts.entries)
            if (!ownerOk(e.owner) || !ownerOk(e.landlord)) return fail("ungueltiger Grundstuecksbesitzer");
    }
    for (const Obstacle& ob : obstacles) {
        if (!ob.type) continue;
        const bool investment = ob.type == kProfessorInvestment || ob.type == kFootballInvestment;
        if (!investment && ob.type != kRockfall && ob.type != kSnow && ob.type != kRain && ob.type != kNails)
            return fail("unbekanntes Hindernis");
        if (investment && (ob.player < 0 || size_t(ob.player) >= money.size())) return fail("Investition ohne Spieler");
    }
    if (int(history.size()) > allowance) return fail("mehr Schritte als erlaubt");
    for (const Hand& h : hands)
        for (uint8_t s : h)
            if (s != Deck::kTaken && s >= g.deck_.size()) return fail("ungueltige Handkarte");
    // Validate the deck on a copy so a failure leaves the game untouched.
    Deck deck = g.deck_;
    if (!deck.restore(order, deckPointer, deckReturn)) return fail("ungueltiger Kartenstapel");
    if (towns.size() != g.economy_.townCount() || money.size() != g.economy_.playerCount())
        return fail("Wirtschaftsdaten passen nicht");

    if (random == Random::Restore) {
        g.rng_ = MsRandom();
        g.rng_.setState(rng);
    }
    g.players_ = players;
    g.economy_.restore(towns, money);
    g.drago_ = drago;
    g.events_ = events;
    g.places_ = places;
    g.obstacles_.restore(obstacles);
    g.randomEvents_ = randomEvents;
    g.offer_ = EventKind(offer);
    g.eventPlayer_ = eventPlayer;
    g.doubleNext_ = doubleNext;
    g.propertyMode_ = propertyMode;
    g.eastOpen_ = eastOpen;
    g.yellowPending_ = yellow;
    g.loadedSeason_ = season;
    g.colorcycle_ = colorcycle != 0;
    g.networkSeats_ = networkSeats;
    // The names as rally.exe's loader reads them with the player block (seg8:AD2B: DS:56,
    // 0x2910 bytes, the name at +1); it does not run the name codes (seg2:6332 is called only
    // at a new game's start, seg4:0E71).
    for (int p = 0; p < kPlayerSlots; ++p)
        if (named[size_t(p)]) g.names_[size_t(p)] = names[size_t(p)];
    g.westValue_ = west;
    g.lastDirection_ = facing;
    g.deck_ = deck;
    g.hands_ = hands;
    g.calendar_ = calendar;
    g.counter_ = MoveCounter(allowance, history);
    g.phase_ = Game::Phase(phase);
    g.current_ = current;
    g.origin_ = origin;
    g.destination_ = destination;
    g.remaining_ = remaining;
    g.risiko_ = risiko;
    g.demoEnd_ = demoEnd;
    g.computerExtraCards_ = extraCards != 0;
    g.totalStages_ = totalStages >= 0 ? totalStages : remaining; // formats 1-3: the stages left
    g.messages_.clear();
    g.pendingAllowance_ = -1; // a spin waiting for its window is not part of a state
    g.followUp_ = Game::FollowUp::None; // nor the rest of a stop (SaveSlots refuses it)
    g.rollUndo_.clear();
    // Nothing of the replaced game's turn survives (a new game through PlayView::newGame, a
    // load): rally.exe clears DS:10, the Steuerlos driver's saved status, at Spiel
    // fortsetzen / Spiel laden (seg4:05F6 / 067B), at a new game (seg4:0DBD) and at the
    // title (seg8:03C5), and restarts the computer's state machine (seg4:0654 / 06D9 /
    // 0EC6 -> seg5:6BF2 -> 6CE8: DS:8CDC / 8CDE / 4E5C / 4E5E / 8D2A = 0).
    g.steerSaved_ = 0;
    g.aiTurn_ = false;
    g.aiCard_ = Game::ComputerCard{};
    g.lastFieldPending_ = false;
    g.aiTown_ = Game::ComputerTown{};
    g.aiTownDone_ = false;
    g.aiShop_ = Game::ComputerShop{};
    g.aiShopDone_ = false;
    g.aiSale_ = Game::ComputerSale{};
    g.aiSaleDone_ = false;
    g.aiFollowUps_ = false;
    g.aiCarry_.clear();
    g.aiSteerless_ = false;
    g.aiRoute_.clear();
    g.aiRoutePlanned_ = false;
    return true;
}

namespace {

std::string parentOf(const std::string& path) {
    const size_t slash = path.find_last_of('/');
    if (slash == std::string::npos) return ".";
    return slash == 0 ? "/" : path.substr(0, slash);
}

std::string errnoText() { return std::strerror(errno); }

} // namespace

bool syncDirectory(const std::string& directory, std::string& error, FileSync sync) {
    const int fd = ::open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) {
        error = "Verzeichnis nicht lesbar: " + directory + " (" + errnoText() + ")";
        return false;
    }
    const int result = sync(fd);
    const int code = errno;
    ::close(fd);
    if (result != 0 && code != EINVAL) {
        errno = code;
        error = "Verzeichnis kann nicht gesichert werden: " + directory + " (" + errnoText() + ")";
        return false;
    }
    return true;
}

bool writeFileAtomic(const std::string& path, const std::string& text, std::string& error, FileSync sync) {
    const std::string temp = path + ".tmp";
    const int fd = ::open(temp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) {
        error = "Spielstand kann nicht geschrieben werden: " + temp + " (" + errnoText() + ")";
        return false;
    }
    auto fail = [&](const std::string& why) {
        error = why + " (" + errnoText() + ")";
        ::unlink(temp.c_str()); // the old file stays as it was
        return false;
    };
    size_t done = 0;
    while (done < text.size()) {
        const ssize_t n = ::write(fd, text.data() + done, text.size() - done);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) {
            ::close(fd);
            return fail("Spielstand kann nicht geschrieben werden: " + temp);
        }
        done += size_t(n);
    }
    if (sync(fd) != 0) {
        const int code = errno;
        ::close(fd);
        errno = code;
        return fail("Spielstand kann nicht gesichert werden: " + temp);
    }
    if (::close(fd) != 0) return fail("Spielstand kann nicht geschrieben werden: " + temp);
    if (std::rename(temp.c_str(), path.c_str()) != 0) return fail("Spielstand kann nicht ersetzt werden: " + path);
    // The new file is in place; without the directory sync a power loss could still
    // bring the old one back, so that is reported as a failed save too.
    return syncDirectory(parentOf(path), error, sync);
}

bool writeSaveFile(const std::string& path, const std::string& text, std::string& error) {
    return writeFileAtomic(path, text, error, ::fsync);
}

bool readSaveFile(const std::string& path, std::string& text, std::string& error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "Spielstand nicht gefunden: " + path;
        return false;
    }
    in.seekg(0, std::ios::end);
    const std::streamoff size = in.tellg();
    if (size < 0 || size > kMaxSaveBytes) {
        error = "Spielstand zu gross oder nicht lesbar: " + path;
        return false;
    }
    in.seekg(0, std::ios::beg);
    std::ostringstream buffer;
    buffer << in.rdbuf();
    text = buffer.str();
    if (std::streamoff(text.size()) > kMaxSaveBytes) { // grew while reading
        error = "Spielstand zu gross: " + path;
        text.clear();
        return false;
    }
    return true;
}

} // namespace dtvr
