// SPDX-License-Identifier: GPL-3.0-only
#include "snapshot.hpp"

#include "save.hpp"

#include <algorithm>
#include <map>
#include <sstream>
#include <vector>

namespace dtvr {

namespace {

constexpr const char* kMagic = "dtvr-snapshot";
constexpr long long kMaxList = 100000; // bound of every list read back
// Counters and notice numbers: far below INT_MAX, so the game's increments cannot overflow.
constexpr long long kCount = 1LL << 30;
constexpr long long kCell = 4095; // map cells (europe.map is far smaller)

std::string hexText(const std::string& s) {
    static const char* digits = "0123456789abcdef";
    std::string out = "x"; // never empty, never a number
    for (unsigned char c : s) {
        out += digits[c >> 4];
        out += digits[c & 15];
    }
    return out;
}

bool unhex(const std::string& h, std::string& out) {
    if (h.empty() || h[0] != 'x' || h.size() % 2 == 0) return false;
    out.clear();
    auto nibble = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
    for (size_t i = 1; i + 1 < h.size(); i += 2) {
        const int hi = nibble(h[i]), lo = nibble(h[i + 1]);
        if (hi < 0 || lo < 0) return false;
        out += char(hi * 16 + lo);
    }
    return true;
}

// One record: a key and its values on one line.
class Line {
public:
    explicit Line(std::ostringstream& o, const char* key) : o_(o) { o_ << key; }
    ~Line() { o_ << '\n'; }
    Line& operator<<(long long v) { o_ << ' ' << v; return *this; }
    Line& text(const std::string& s) { o_ << ' ' << hexText(s); return *this; }
private:
    std::ostringstream& o_;
};

// The values of one record, read in order with bounds.
class Fields {
public:
    Fields() = default;
    explicit Fields(std::vector<std::string> words) : w_(std::move(words)) {}
    bool num(long long& v, long long lo, long long hi) {
        if (i_ >= w_.size()) return false;
        const std::string& s = w_[i_++];
        size_t used = 0;
        try { v = std::stoll(s, &used); } catch (...) { return false; }
        return used == s.size() && v >= lo && v <= hi;
    }
    template <class T> bool get(T& out, long long lo, long long hi) {
        long long v = 0;
        if (!num(v, lo, hi)) return false;
        out = T(v);
        return true;
    }
    bool flag(bool& b) { return get(b, 0, 1); }
    bool text(std::string& s) { return i_ < w_.size() && unhex(w_[i_++], s); }
    bool done() const { return i_ == w_.size(); }
private:
    std::vector<std::string> w_;
    size_t i_ = 0;
};


} // namespace

std::string SnapshotCodec::encode(const Game& g) {
    std::ostringstream o;
    o << kMagic << ' ' << kVersion << '\n';
    const std::string save = SaveCodec::encode(g);
    { Line(o, "save").text(save); }
    { Line(o, "phase") << int(g.phase_); }
    { Line(o, "ai") << g.aiTurn_ << g.aiPlayer_ << g.aiSteerless_ << g.steerSaved_ << g.aiRoutePlanned_
                    << g.aiTownDone_ << g.aiShopDone_ << g.aiSaleDone_ << g.aiFollowUps_; }
    {
        Line l(o, "airoute");
        l << (long long)g.aiRoute_.size();
        for (int f : g.aiRoute_) l << f;
    }
    { Line(o, "aicard") << g.aiCard_.slot << g.aiCard_.target << g.aiCard_.discard; }
    {
        Line l(o, "aitown");
        l << g.aiTown_.pending << g.aiTown_.town << (long long)g.aiTown_.next << (long long)g.aiTown_.actions.size();
        for (const AiAction& a : g.aiTown_.actions) l << a.kind << a.value;
    }
    {
        Line l(o, "aishop");
        l << g.aiShop_.pending << (long long)g.aiShop_.next << (long long)g.aiShop_.actions.size();
        for (const AiAction& a : g.aiShop_.actions) l << a.kind << a.value;
    }
    {
        Line l(o, "aisale");
        l << g.aiSale_.pending << (long long)g.aiSale_.next << (long long)g.aiSale_.list.size();
        for (const auto& [town, entry] : g.aiSale_.list) l << town << entry;
    }
    {
        Line l(o, "aicarry");
        l << (long long)g.aiCarry_.size();
        for (const std::string& s : g.aiCarry_) l.text(s);
    }
    { Line(o, "question") << g.question_.card << int(g.question_.direction) << g.obstacleConfirmed_; }
    { Line(o, "barrier") << g.barrierStop_ << g.barrierCell_.x << g.barrierCell_.y; }
    { Line(o, "risikox") << g.risiko_.pending << g.risiko_.firstWait << g.risiko_.shownLight << g.risiko_.shownButton
                         << g.risikoPresses_ << g.risikoPressLight_ << g.risikoPressButton_; }
    { Line(o, "flags") << g.demo_ << g.forcedSale_ << g.timeLimitOn_ << g.timeLimitActive_ << g.timeLimitLeft_
                       << g.timeLimitOver_ << g.pendingAllowance_ << g.lastFieldPending_ << g.flightReturn_
                       << g.turnSerial_ << g.mapCanvas_; }
    { Line(o, "windows") << g.spinPresentation_ << g.arrivalConfirm_ << g.investmentWindow_ << g.computerCardWindow_
                         << g.computerTownWindow_ << g.computerShopWindow_ << g.computerSaleWindow_
                         << g.balanceWindow_ << g.statementWindow_; }
    {
        Line l(o, "airports");
        for (int t : g.airports_) l << t;
    }
    {
        Line l(o, "reels");
        l << (long long)g.lastReels_.size();
        for (int r : g.lastReels_) l << r;
    }
    { Line(o, "rollundo").text(g.rollUndo_); }
    { Line(o, "dragox") << g.dragoPlacements_ << g.dragoFormChanges_ << g.dragoStartSide_ << g.dragoHandOvers_
                        << g.dragoHandOverFrom_ << g.dragoFormChangeNotice_ << g.dragoHandOverNotice_; }
    { Line(o, "carry") << g.carry_.serial << g.carry_.player << g.carry_.turn << g.carry_.from << g.carry_.to
                       << g.carry_.corner << g.carry_.notice; }
    { Line(o, "serials") << g.spinSerial_ << g.nextNotice_ << g.changeCandidate_ << g.startedPlayer_ << g.masterStarts_
                         << g.seasonChanges_; }
    {
        Line l(o, "names");
        for (const std::string& n : g.names_) l.text(n);
    }
    {
        Line l(o, "jumps");
        for (int j : g.jumps_) l << j;
    }
    { Line(o, "balance") << g.balanceSerial_ << g.balanceChoice_ << g.balanceIntro_ << g.balanceClosing_
                         << g.balanceClosed_ << (long long)g.balanceAnnounced_ << (long long)g.balanceSpoken_; }
    {
        const TurnChange& t = g.balanceTurn_;
        Line l(o, "balanceturn");
        l << t.player << t.monthsAdvanced << t.yearsEnded << t.suspended << t.resumePlayer << t.statement
          << (long long)t.satOut.size();
        for (int p : t.satOut) l << p;
        l << (long long)t.texts.size();
        for (const SitOutText& s : t.texts) l << s.text << s.player << s.sound;
    }
    {
        Line l(o, "balanceentries");
        l << (long long)g.balance_.size();
        for (const Game::BalanceEntry& e : g.balance_) l << e.player << e.variant << e.positive << e.letter;
    }
    { Line(o, "statement") << g.statementMaster_ << g.statementSerial_ << g.statementPlayer_; }
    { Line(o, "announce") << g.announceSerial_ << g.announceMode_ << g.announceVariant_ << g.lightStart_
                          << g.lightReached_; }
    { Line(o, "finish") << g.finishSerial_ << g.finishField_ << g.finishPlayer_ << g.finishNotice_ << g.announceNotice_
                        << int(g.followUp_) << g.stageReached_; }
    { Line(o, "finishmusic").text(g.finishMusic_); }
    o << "end\n";
    return o.str();
}

bool SnapshotCodec::decode(Game& game, const std::string& text, std::string& error) {
    // Checked on a copy first (a Game cannot be assigned: it refers to its board), then
    // read into `game`, which then cannot fail.
    Game probe(game);
    if (!fill(probe, text, error)) return false;
    return fill(game, text, error);
}

bool SnapshotCodec::fill(Game& g, const std::string& text, std::string& error) {
    auto fail = [&](const std::string& why) { error = "Snapshot: " + why; return false; };
    std::istringstream in(text);
    std::string line;
    if (!std::getline(in, line) || line != std::string(kMagic) + ' ' + std::to_string(kVersion))
        return fail("unbekanntes Format");
    std::map<std::string, Fields> records;
    bool ended = false;
    while (std::getline(in, line)) {
        if (line == "end") { ended = true; break; }
        std::istringstream words(line);
        std::string key;
        words >> key;
        std::vector<std::string> w;
        for (std::string x; words >> x;) w.push_back(x);
        if (!records.emplace(key, Fields(std::move(w))).second) return fail("doppelter Eintrag " + key);
    }
    if (!ended) return fail("unvollstaendig");
    std::string at;
    auto rec = [&](const char* key) -> Fields* {
        at = key;
        const auto it = records.find(key);
        return it == records.end() ? nullptr : &it->second;
    };
    // The save part (generator restored); a phase a save cannot hold is put back below.
    std::string save;
    Fields* f = rec("save");
    if (!f || !f->text(save) || !f->done()) return fail("save");
    int phase = 0;
    if (!(f = rec("phase")) || !f->get(phase, 0, int(Game::Phase::Statement)) || !f->done()) return fail("phase");
    if (phase > int(Game::Phase::Risiko)) { // Balance / Statement: the save line says Roll
        const size_t at = save.find("\nturn ");
        if (at == std::string::npos) return fail("turn");
        const size_t value = at + 6, space = save.find(' ', value);
        if (space == std::string::npos) return fail("turn");
        save.replace(value, space - value, "0");
    }
    std::string saveError;
    if (!SaveCodec::decode(g, save, saveError, SaveCodec::Random::Restore)) return fail(saveError);
    g.phase_ = Game::Phase(phase);
    // Bounds from the game's own data: fields, towns, card types, players. Counters stay far
    // below INT_MAX (kCount) so that the game's increments cannot overflow.
    const long long P = kPlayerSlots - 1;
    const long long F = (long long)g.board_.fields.size() - 1;
    const long long T = (long long)g.towns_.size() - 1;
    const long long K = kCardTypes - 1;
    const long long C = kCount;
    const long long TARGET = std::max({P, T, 4LL}); // a player, a direction 1..4 or a town
    bool ok = true;
    auto list = [&](Fields& r, long long& n) { return r.num(n, 0, kMaxList); };
    if ((f = rec("ai"))) {
        ok = f->flag(g.aiTurn_) && f->get(g.aiPlayer_, -1, P) && f->flag(g.aiSteerless_) && f->get(g.steerSaved_, 0, 2)
             && f->flag(g.aiRoutePlanned_) && f->flag(g.aiTownDone_) && f->flag(g.aiShopDone_)
             && f->flag(g.aiSaleDone_) && f->flag(g.aiFollowUps_) && f->done();
    } else ok = false;
    long long n = 0;
    if (ok && (ok = (f = rec("airoute")) && list(*f, n))) {
        g.aiRoute_.assign(size_t(n), 0);
        for (int& v : g.aiRoute_) ok = ok && f->get(v, 0, F);
        ok = ok && f->done();
    }
    if (ok) ok = (f = rec("aicard")) && f->get(g.aiCard_.slot, -1, 7) && f->get(g.aiCard_.target, -1, TARGET)
                 && f->flag(g.aiCard_.discard) && f->done();
    // {kind, value}: a town plan's {0 Kaufen / 2 Karte, entry 0..9 or hand slot 0..7}, a
    // shop plan's {0 Kaufen / 1 Verkaufen, card type}.
    auto actions = [&](std::vector<AiAction>& out, long long maxKind, long long maxValue) {
        if (!list(*f, n)) return false;
        out.assign(size_t(n), AiAction{0, 0});
        for (AiAction& a : out)
            if (!f->get(a.kind, 0, maxKind) || !f->get(a.value, 0, maxValue)) return false;
        return f->done();
    };
    long long next = 0;
    if (ok) ok = (f = rec("aitown")) && f->flag(g.aiTown_.pending) && f->get(g.aiTown_.town, -1, T)
                 && f->num(next, 0, kMaxList) && actions(g.aiTown_.actions, 2, 9)
                 && size_t(next) <= g.aiTown_.actions.size();
    if (ok) g.aiTown_.next = size_t(next);
    if (ok) ok = (f = rec("aishop")) && f->flag(g.aiShop_.pending) && f->num(next, 0, kMaxList)
                 && actions(g.aiShop_.actions, 1, K) && size_t(next) <= g.aiShop_.actions.size();
    if (ok) g.aiShop_.next = size_t(next);
    if (ok && (ok = (f = rec("aisale")) && f->flag(g.aiSale_.pending) && f->num(next, 0, kMaxList) && list(*f, n))) {
        g.aiSale_.list.assign(size_t(n), {0, 0});
        for (auto& [town, entry] : g.aiSale_.list) ok = ok && f->get(town, 0, T) && f->get(entry, 0, 9);
        ok = ok && f->done() && size_t(next) <= g.aiSale_.list.size();
        if (ok) g.aiSale_.next = size_t(next);
    }
    if (ok && (ok = (f = rec("aicarry")) && list(*f, n))) {
        g.aiCarry_.assign(size_t(n), std::string());
        for (std::string& s : g.aiCarry_) ok = ok && f->text(s);
        ok = ok && f->done();
    }
    int direction = 0;
    if (ok) ok = (f = rec("question")) && f->get(g.question_.card, -1, K) && f->get(direction, 0, 4)
                 && f->flag(g.obstacleConfirmed_) && f->done();
    g.question_.direction = Direction(direction);
    if (ok) ok = (f = rec("barrier")) && f->get(g.barrierStop_, 0, 4) && f->get(g.barrierCell_.x, -1, kCell)
                 && f->get(g.barrierCell_.y, -1, kCell) && f->done();
    if (ok) ok = (f = rec("risikox")) && f->get(g.risiko_.pending, 0, 2) && f->flag(g.risiko_.firstWait)
                 && f->get(g.risiko_.shownLight, -1, 16) && f->get(g.risiko_.shownButton, 0, 2)
                 && f->get(g.risikoPresses_, 0, C) && f->get(g.risikoPressLight_, -1, 16)
                 && f->get(g.risikoPressButton_, 0, 2) && f->done();
    if (ok) ok = (f = rec("flags")) && f->flag(g.demo_) && f->flag(g.forcedSale_) && f->flag(g.timeLimitOn_)
                 && f->flag(g.timeLimitActive_) && f->get(g.timeLimitLeft_, 0, C)
                 && f->get(g.timeLimitOver_, 0, C) && f->get(g.pendingAllowance_, -1, C)
                 && f->flag(g.lastFieldPending_) && f->flag(g.flightReturn_) && f->get(g.turnSerial_, 0, C)
                 && f->get(g.mapCanvas_, 640, 1024) && f->done();
    if (ok) ok = (f = rec("windows")) && f->flag(g.spinPresentation_) && f->flag(g.arrivalConfirm_)
                 && f->flag(g.investmentWindow_) && f->flag(g.computerCardWindow_) && f->flag(g.computerTownWindow_)
                 && f->flag(g.computerShopWindow_) && f->flag(g.computerSaleWindow_) && f->flag(g.balanceWindow_)
                 && f->flag(g.statementWindow_) && f->done();
    if (ok && (ok = (f = rec("airports")) != nullptr)) {
        for (int& t : g.airports_) ok = ok && f->get(t, -1, T);
        ok = ok && f->done();
    }
    if (ok && (ok = (f = rec("reels")) && list(*f, n) && n <= 16)) {
        g.lastReels_.assign(size_t(n), 0);
        for (int& r : g.lastReels_) ok = ok && f->get(r, 0, 9);
        ok = ok && f->done();
    }
    if (ok) ok = (f = rec("rollundo")) && f->text(g.rollUndo_) && f->done();
    if (ok) ok = (f = rec("dragox")) && f->get(g.dragoPlacements_, 0, C) && f->get(g.dragoFormChanges_, 0, C)
                 && f->get(g.dragoStartSide_, 0, 3) && f->get(g.dragoHandOvers_, 0, C)
                 && f->get(g.dragoHandOverFrom_, -1, F) && f->get(g.dragoFormChangeNotice_, -1, C)
                 && f->get(g.dragoHandOverNotice_, -1, C) && f->done();
    if (ok) ok = (f = rec("carry")) && f->get(g.carry_.serial, 0, C) && f->get(g.carry_.player, -1, P)
                 && f->get(g.carry_.turn, -1, P) && f->get(g.carry_.from, -1, F) && f->get(g.carry_.to, -1, F)
                 && f->get(g.carry_.corner, 0, 3) && f->get(g.carry_.notice, -1, C) && f->done();
    if (ok) ok = (f = rec("serials")) && f->get(g.spinSerial_, 0, C) && f->get(g.nextNotice_, 0, C)
                 && f->get(g.changeCandidate_, -1, P) && f->get(g.startedPlayer_, -1, P)
                 && f->get(g.masterStarts_, 0, C) && f->get(g.seasonChanges_, 0, C) && f->done();
    if (ok && (ok = (f = rec("names")) != nullptr)) {
        for (std::string& name : g.names_) ok = ok && f->text(name) && name.size() <= 256;
        ok = ok && f->done();
    }
    if (ok && (ok = (f = rec("jumps")) != nullptr)) {
        for (int& j : g.jumps_) ok = ok && f->get(j, 0, C);
        ok = ok && f->done();
    }
    long long announced = 0, spoken = 0;
    // seg8:88C6: the choice rand() % 7, the opening rand() % 4, the closing letter 4 or 5.
    if (ok) ok = (f = rec("balance")) && f->get(g.balanceSerial_, 0, C) && f->get(g.balanceChoice_, 0, 6)
                 && f->get(g.balanceIntro_, 0, 3) && f->get(g.balanceClosing_, 4, 5)
                 && f->flag(g.balanceClosed_) && f->num(announced, 0, kPlayerSlots) && f->num(spoken, 0, kPlayerSlots)
                 && f->done();
    if (ok && (ok = (f = rec("balanceturn")) != nullptr)) {
        TurnChange& t = g.balanceTurn_;
        ok = f->get(t.player, -1, P) && f->get(t.monthsAdvanced, 0, C) && f->get(t.yearsEnded, 0, C)
             && f->flag(t.suspended) && f->get(t.resumePlayer, -1, P) && f->flag(t.statement) && list(*f, n)
             && n <= 64;
        if (ok) t.satOut.assign(size_t(n), 0);
        for (int& p : t.satOut) ok = ok && f->get(p, 0, P);
        ok = ok && list(*f, n) && n <= 64;
        if (ok) t.texts.assign(size_t(n), SitOutText{});
        for (SitOutText& s : t.texts)
            ok = ok && f->get(s.text, 0, C) && f->get(s.player, -1, P) && f->get(s.sound, -1, 255);
        ok = ok && f->done();
    }
    if (ok && (ok = (f = rec("balanceentries")) && list(*f, n) && n <= kPlayerSlots)) {
        g.balance_.assign(size_t(n), Game::BalanceEntry{});
        for (Game::BalanceEntry& e : g.balance_)
            ok = ok && f->get(e.player, -1, P) && f->get(e.variant, -1, 3) && f->flag(e.positive)
                 && f->get(e.letter, 0, 6);
        ok = ok && f->done() && size_t(announced) <= g.balance_.size() && size_t(spoken) <= g.balance_.size();
    }
    g.balanceAnnounced_ = size_t(announced);
    g.balanceSpoken_ = size_t(spoken);
    if (ok) ok = (f = rec("statement")) && f->flag(g.statementMaster_) && f->get(g.statementSerial_, 0, C)
                 && f->get(g.statementPlayer_, -1, P) && f->done();
    if (ok) ok = (f = rec("announce")) && f->get(g.announceSerial_, 0, C) && f->get(g.announceMode_, 0, 3)
                 && f->get(g.announceVariant_, 0, 4) && f->get(g.lightStart_, -1, F)
                 && f->get(g.lightReached_, -1, F) && f->done();
    int followUp = 0;
    if (ok) ok = (f = rec("finish")) && f->get(g.finishSerial_, 0, C) && f->get(g.finishField_, -1, F)
                 && f->get(g.finishPlayer_, -1, P) && f->get(g.finishNotice_, -1, C)
                 && f->get(g.announceNotice_, -1, C) && f->get(followUp, 0, int(Game::FollowUp::StagePlace))
                 && f->get(g.stageReached_, -1, F) && f->done();
    g.followUp_ = Game::FollowUp(followUp);
    if (ok) ok = (f = rec("finishmusic")) && f->text(g.finishMusic_) && f->done();
    if (!ok) return fail("ungueltiger oder fehlender Eintrag " + at);
    // The presentation queues are the host's output, not state: the restored game has none.
    g.notices_.clear();
    g.sounds_.clear();
    g.films_.clear();
    g.music_.clear();
    g.messages_.clear();
    return true;
}

uint64_t SnapshotCodec::hash(const Game& game) {
    uint64_t h = 1469598103934665603ull;
    for (unsigned char c : encode(game)) {
        h ^= c;
        h *= 1099511628211ull;
    }
    return h;
}

} // namespace dtvr
