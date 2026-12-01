// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "board.hpp"
#include "worldmap.hpp"

#include <array>
#include <functional>
#include <string>
#include <cstdint>
#include <vector>

namespace dtvr {

// seg10:368A (_ftol): the control word is set to chop (or ah,0x0C at 36A4), the value
// stored with fistp QWORD (36AE) and its low 32 bits returned in dx:ax (36B6 / 36B9).
// NaN, infinities and values outside the 64-bit range make fistp store the integer
// indefinite 0x8000000000000000 (invalid operation masked), whose low 32 bits are 0.
int32_t ftol(double v);

// Microsoft C runtime rand()/srand() as linked into rally.exe (seg10:1DDE / 1DC6).
class MsRandom {
public:
    explicit MsRandom(uint16_t seed = 1) { srand(seed); }
    void srand(uint16_t seed) { state_ = seed; } // high word cleared, as at seg10:1DD1
    int rand();
    // seg6:1343: n <= 0 -> 0, otherwise rand() % (n + 1), i.e. 0..n.
    int random(int n);
    uint32_t state() const { return state_; }
    void setState(uint32_t state) { state_ = state; } // save support

private:
    uint32_t state_ = 1;
};

// Slot machine (seg2:6426 setup, seg2:776A reels, seg2:7EC2 sum): each reel is
// random(maximum) + 1; the move allowance is the sum. WM_USER+6 uses 1 reel with
// maximum 5 (a value of 1..6).
std::vector<int> spinReels(MsRandom& rng, int reels, int maximum);

enum class Direction : uint8_t { None = 0, Up = 1, Right = 2, Down = 3, Left = 4 };
Direction opposite(Direction d); // table DS:19E4 = {0, 3, 4, 1, 2}

// europe.pit: 8192 uint16; entries 0x1000 + tile hold per-tile flags (seg2:3260).
class TileProperties {
public:
    static constexpr uint16_t kField = 0x01;     // field marker cell
    static constexpr uint16_t kRoad = 0x02;      // movement requires it in the step direction
    static constexpr uint16_t kSeaRoute = 0x04;  // with kRoad: seaway (seg2:1EB5 checks both)
    static constexpr uint16_t kWater = 0x08;
    static constexpr uint16_t kViewPoint = 0x10; // stop only with [Setup] Views (seg2:1DE2)
    static constexpr uint16_t kUnknown20 = 0x20;

    explicit TileProperties(const std::vector<uint8_t>& pit); // throws on wrong size
    uint16_t tile(unsigned index) const { return flags_[index & WorldMap::kTileMask]; }
    // OR of both layers' tile flags; cells outside the map read tile 0 like seg6:26B6.
    uint16_t cell(const WorldMap& map, int x, int y) const;

private:
    std::array<uint16_t, 0x1000> flags_{};
};

// Field step counter of seg2:3620. `allowance` = -1 means unlimited, 0 blocks movement.
// A step opposite to the last recorded one takes that step back.
class MoveCounter {
public:
    explicit MoveCounter(int allowance = 0) : allowance_(allowance) {}
    // Save support: a counter with the steps already taken.
    MoveCounter(int allowance, std::vector<Direction> history) : allowance_(allowance), history_(std::move(history)) {}
    const std::vector<Direction>& history() const { return history_; }
    bool step(Direction d, bool commit = true);
    // What step(d, false) returns, without its backtrack_ write.
    bool allows(Direction d) const;
    int allowance() const { return allowance_; }
    int taken() const { return int(history_.size()); }
    bool lastWasBacktrack() const { return backtrack_; }

private:
    int allowance_;
    std::vector<Direction> history_;
    bool backtrack_ = false;
};

// Breadth-first distances over the field graph from `start` (seg2:43A8): at most
// 80 levels; a field whose flagset & blockMask != 0 is not expanded. -1 = unreached.
std::vector<int> fieldDistances(const Board& board, int start, uint16_t blockMask = 0);

// The word array DS:22 as seg2:43A8(from, to) leaves it: the distances from `to` with
// the mask DS:A10F of the call, 0xFFFF for a field not reached within 80 levels
// (seg2:43F9-4428 fill, 4449 limit). Every call site passes DS:A10D as `to` except the
// route seg2:9996, which restores the table at once (seg2:9B73 / 9B8F), so outside the
// stage change (seg2:1486-154A) the array holds the distances from the destination
// with the current mask (round R3b, docs/formats.md "Field distances").
std::vector<uint16_t> distanceTable(const Board& board, int to, uint16_t mask);

// Route of seg2:9996: distances from `to` with no mask, then from `from` always take
// the first neighbour (up, right, down, left) with a smaller distance. Includes both
// ends; empty if unreachable.
std::vector<int> fieldRoute(const Board& board, int from, int to);

// Arrival (seg2:0D38): the field action runs when the vehicle is on a field,
// grid-aligned ((x | y) & 15 == 0, seg2:2C0F), the steps taken equal the
// allowance or the allowance is unlimited, and no dialog is open (DS:9EDE == 0).
bool arrivalTriggers(int field, int x, int y, int taken, int allowance, bool dialogOpen);

// Money outcome of a blue (kind 1, gain) or red (kind 2, loss) field, seg2:0D85 /
// seg2:0F15. Month tables from seg2:0BD7..0C4A, factors DS:85DE (0.5) and DS:85E6
// (0.75). Random calls in the original order: amount, then message.
struct MoneyEvent {
    double amount = 0;   // positive for kind 1, negative for kind 2; inflation applied
    int base = 0;        // amount before inflation
    int minimum = 0, maximum = 0; // range for this month before inflation
    int textId = 0;      // string resource 4001+0..14 (blue) or 4101+0..13 (red)
};
MoneyEvent moneyField(int kind, int month, double inflation, MsRandom& rng);
// The range only, without consuming random numbers.
MoneyEvent moneyRange(int kind, int month);

// Dr. Drago's money amount (seg2:B793): blue-field month table x form factor
// (0.5, 1.0, 2.0 for forms 0, 1, 2), drawn like a money field, times inflation.
double dragoAmount(int month, int form, double inflation, MsRandom& rng);

// Yearly inflation step (seg2:079E): factor *= 1.01 + 0.01 * random(5), i.e. +1..6 %.
// The game starts with 1.0 (seg4:0DFD copies DS:8586).
double inflateYear(double factor, MsRandom& rng);

// Destination town reward (seg2:11A6): 300,000 (DS:85EE) or, when DS:A104 != 0,
// 100,000 (DS:85F6), times inflation.
double destinationReward(bool alternative, double inflation);

// ---- Players, months and stages (round 6) ----

// The parts of a 0x522-byte player record that the turn logic reads.
struct PlayerSlot {
    uint8_t status = 0;   // +0x00: 0 = inactive; 1 is required for "humans left" (seg2:5C5A)
    uint16_t flags = 0;   // +0x40: bit 1 / bit 2 = sit out one turn, bit 3 cleared on turn change
    int field = -1;       // +0x3C: field the player stands on
};
constexpr int kPlayerSlots = 8;
int activePlayerCount(const std::vector<PlayerSlot>& players); // seg2:0368
// First active slot (seg2:1A41); 0 when none is active.
int firstActivePlayer(const std::vector<PlayerSlot>& players);
// Dr. Drago at a normal stage change (seg2:1495-1535): one player in play -> the first
// (seg2:1A41); otherwise the slot in play whose field (+0x3C) has the largest word of
// `table` (DS:22), compared unsigned from 0 (seg2:1506 jbe): ties keep the earlier
// slot, 0xFFFF wins, all 0 gives the first. A field outside the table is skipped.
int stageDragoPlayer(const std::vector<PlayerSlot>& players, const std::vector<uint16_t>& table);

struct Calendar {
    int month = 0;          // DS:A100, counts up without wrapping; month % 12 is used
    int year = 0;           // DS:A102
    double inflation = 1.0; // DS:A11B
};

// Dr. Drago's laugh seg2:BB48: random(1) (seg2:BB5E) picks sound 3 Lachen01 (0) or
// 29 Lachen02 (1) for seg1:2C9B on channel 5 (seg2:BB73 / BB84). Every Drago message
// with his picture calls it right before its modal window seg6:51EA opens.
constexpr int kDragoLaughChannel = 5;
int dragoLaugh(MsRandom& rng);
// The options window's Wave switch (seg1:B2FC ff.): switched on, WaveMix opens (seg1:2B9A)
// and, when it works, seg2:BB48 laughs from the game's generator. -1: no laugh (switched
// off, or no sound device: rally.exe then returns at seg1:B31D without a draw).
int waveSwitchLaugh(bool switchedOn, bool deviceOpen, MsRandom& rng);

// A sit-out message on the way of nextPlayer: the language text, the player and the
// channel-5 sound that starts before the message opens (-1: none from the rules).
struct SitOutText {
    int text = 0;
    int player = -1;
    int sound = -1;
};

struct TurnChange {
    int player = -1;               // -1 when no player is active
    int monthsAdvanced = 0;
    int yearsEnded = 0;
    std::vector<int> satOut;       // players that consumed a sit-out flag
    std::vector<SitOutText> texts; // announced on the way
    // The year balance hook asked to wait (round 144): the change stopped after the
    // inflation, before the credits are cleared; resume with nextPlayer(..., resumePlayer).
    bool suspended = false;
    int resumePlayer = -1;
    // The monthly statement hook asked to wait (round R1): the change stopped after the
    // settlement, before seg1:8CBA; resume with nextPlayer(..., resumePlayer, true).
    bool statement = false;
};
// Callbacks so the economy runs at the original points of seg2:0784-07EB.
struct TurnHooks {
    std::function<void()> chargeCredits;    // year end, before the settlement (seg1:8AA7)
    std::function<void()> settleMonth;      // every month advance (seg1:85F9)
    // Year end, after inflation: BILANZ (seg2:07C5 -> seg8:88C6). True suspends the
    // change until the show has ended (its draws follow the viewer's input).
    std::function<bool()> yearBalance;
    std::function<void()> clearYearRent;    // year end, after the balance (seg1:8BC6)
    std::function<void()> clearCredits;     // year end, after the balance (seg1:8B41)
    // Months 0..10 after the settlement: the statement STAT (seg2:07E1 -> seg1:972F) with
    // the new player (DS:94E2). True suspends the change until the window has closed.
    std::function<bool(int)> monthStatement;
    std::function<void()> clearMonth;       // every month advance, last (seg1:8CBA at seg2:07E6)
    // A sit-out's modal message (seg2:096F / 0A0D, Dr. Drago's block seg2:B74D) where
    // rally.exe shows it: before the sit-out hook and before later players' events.
    // Without it the texts are collected in TurnChange::texts. `sound`: see SitOutText.
    std::function<void(const SitOutText&)> announce;
    std::function<void(int)> afterSitOut;   // Dr. Drago acts on a sit-out turn (seg2:0977 / 0A15)
    std::function<void(int)> afterPlayerChange; // event trigger seg8:1624 (seg2:07EF/07FC)
    // The turn start seg2:0407 (seg2:07F4 / 0801) of every candidate, right after its
    // events and before the sit-out check seg2:089D (0806): sleepers get it as well.
    std::function<void(int)> turnStart;
    int dragoHolder = -1;                   // DS:9CFC for flag bit 0
};

// nextPlayer of seg2:06FC: cyclic order over 8 slots skipping inactive ones. When
// the order reaches the first active slot the month advances; at month % 12 == 11
// the year ends first (credits, settlement, year + 1, inflation, clear credits).
// Bit 3 (cards blocked) of the player whose turn ends is cleared once before the
// loop (seg2:072D; a sit-out loops back to 0732 behind it). Every candidate gets its
// events (seg8:1624) and its turn start (seg2:0407), then seg2:089D checks the new player's flags: bit 0 (Dr. Drago's block) is
// cleared and the player sits out only while holding Dr. Drago (seg2:C00C, text
// random(4), then the laugh random(1) of seg2:BB48 at seg2:C067); otherwise bit 1 or bit 2 make the player sit out once (text random(2),
// then the sit-out hook). The search continues after a sit-out.
// `resumePlayer` >= 0 continues a suspended change right after the year balance or,
// with `afterStatement`, right after the monthly statement.
TurnChange nextPlayer(std::vector<PlayerSlot>& players, int current, Calendar& calendar, MsRandom& rng,
                      const TurnHooks& hooks = {}, int resumePlayer = -1, bool afterStatement = false);

// Target player of a card (seg2:51EA): with one active player the first active
// slot, with two the other active player, otherwise the requested active
// player other than `current` (chosen in a dialog); -1 if that is not valid.
int resolveTarget(const std::vector<PlayerSlot>& players, int current, int requested);
// seg2:51EA(0xFF): like resolveTarget, but every active player (the current one
// included) may be chosen; with two players the dialog is shown as well.
int resolveAnyTarget(const std::vector<PlayerSlot>& players, int requested);

// seg2:47D2: random(fields - 1) until the field is not masked (DS:A10F) and its
// cell, inflated by 3 (seg2:46C8), does not touch the visible map area (seg2:42A4
// compares inclusively).
struct CellRect { int left = 0, top = 0, right = 0, bottom = 0; };
int pickHiddenField(const Board& board, uint16_t routeMask, const CellRect& view, MsRandom& rng);
// The visible map area in cells while seg3:28ED carries a player away (Tschüss,
// Flugzeug): zoom 1 (seg6:2E54(2) halves the viewport DS:94DE / 94E0 of the original
// canvas, 640 / 800 / 1024 wide), centred on the player's cell (seg2:3216 ->
// seg6:3064, clamped by seg6:2B19); seg2:46C8 takes origin .. origin + size >> 4.
CellRect carryView(const Field& at, int canvasWidth);
constexpr uint16_t kFlagCardsBlocked = 0x08; // checked at seg2:0B29, texts 1020-1022
constexpr uint16_t kFlagSteerless = 0x20;    // card Steuerlos (seg3:1994), used at seg2:0A6F

// Start field: first kind-6 field whose town name equals `name` ignoring ASCII case
// (seg2:0000 with DS:1A00 = "LONDON", compared by _fstricmp seg10:22CA).
int startField(const Board& board, const std::vector<Town>& towns, const std::string& name = "LONDON");

// New destination (seg5:1E2C): candidates are all kind-6 fields in field order
// (seg5:1D70). Repeat idx = random(count) until the slot is filled, differs from
// `origin` and `current`, its field has no flagset & mask bits, and no active
// player's +0x3C equals idx. The last test compares a field number with the list
// index; this mirrors the original code. Returns -1 if no candidate exists.
int chooseDestination(const Board& board, const std::vector<PlayerSlot>& players, int origin,
                      int current, uint16_t mask, MsRandom& rng);
// The candidate list DS:1A (seg5:1D70): the kind-6 fields in field order, at most 60.
std::vector<int> destinationCandidates(const Board& board);

// The last stage's destination (round R3a). The announcement seg7:372F(3) never stores
// its draw (seg7:3755) in DS:A10D; it searches the list DS:1A in order for the town
// name (seg2:271C, the first town at the field's cell) "BRÜSSEL" or "brüssel"
// (DS:4E4B / 4E53, code page 850) with lstrcmpi at the end (seg7:4B89-4C22), after
// the same search with "brussels" (DS:4E11 / 4E19 / 4E21, seg7:47AB-4867) once the
// first voice is done. Returns that field, otherwise `current` (DS:A10D unchanged).
// lstrcmpi is modelled as ASCII case folding with other bytes compared exactly;
// the German towns match "brüssel" by ASCII folding alone.
int lastStageDestination(const Board& board, const std::vector<Town>& towns, int current);

// seg2:5067: the start facing of a vehicle on `field`: the first direction (1 up, 2
// right, 3 down, 4 left) with a link (record +2 + 2k != 0xFFFF, seg2:5107-5123);
// 0 when the field has no link (seg2:51D8 leaves the animation unchanged).
int startFacing(const Field& field);

// seg2:5CDE: before the last stage the players in play are moved, in slot order, to
// consecutive cells of a 12-cell table starting at `first` = random(12 - players in
// play) (seg2:5D51-5D66). x at [bp-0xE], y at [bp-0x1A] (seg2:5CF2-5D4D).
struct MapCell { uint8_t x = 0, y = 0; };
constexpr std::array<MapCell, 12> kMasterStartCells{{
    {0x05, 0x05}, {0x14, 0xE2}, {0x37, 0xF5}, {0x44, 0xFD}, {0x51, 0xFD}, {0x70, 0xFD},
    {0x94, 0xFA}, {0xA0, 0xF5}, {0xA0, 0xEA}, {0xBF, 0xDC}, {0xD3, 0xD7}, {0xC7, 0xC0}}};
// Per slot the field the player is moved to: of all fields at the slot's cell the
// last in field order (the loop seg2:5D9B-5E81 does not stop at a match), -1 for
// slots not in play and for a cell without a field (the player stays). `first` is
// the draw; the table index of the n-th player in play is first + n.
std::array<int, kPlayerSlots> masterStartFields(const Board& board, const std::vector<PlayerSlot>& players,
                                                 int first);

// Stages: DS:A104 = remaining stages from [MAIN] Rounds (new-game default 99).
struct StageResult {
    double reward = 0;  // 100,000 or 300,000 times inflation
    bool gameOver = false;
    bool lastStageNext = false; // remaining dropped to 0: the next destination ends the game
    int remaining = 0;
};
// Reaching the destination (seg2:11A6 / 12D8 / 1438).
StageResult reachDestination(int remaining, double inflation);

// Fields where a walk of exactly `steps` field steps can end when every step is
// counted by MoveCounter (reversals undo, so only non-reversing walks count).
std::vector<int> fieldsAfterSteps(const Board& board, int start, int steps);

} // namespace dtvr
