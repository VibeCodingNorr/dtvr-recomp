// SPDX-License-Identifier: GPL-3.0-only
// The command vocabulary of the authority boundary (no SDL; docs/architecture.md
// "Multiplayer", stage A1).
//
// A command is the input of a human player as the game window or the terminal mode turns
// it into a call of Game today: one kind per Game mutator a person triggers. Steps that
// the presentation's clock drives (the slot window's end, Risiko's ticks, a computer's
// stages, the TimeOut seconds, the automatic end of a turn, the year balance's show, the
// computer replays in the original windows) are not commands; they stay direct calls of
// Game until stage A3 (docs/architecture.md, "Stand A1").
#pragma once

#include <cstdint>

namespace dtvr {

enum class CommandKind : uint8_t {
    Roll,              // Game::roll (menu 1030 Würfeln, seg2:6426)
    CancelRoll,        // Game::cancelRoll(a = reels drawn 0/1) (seg2:69AD)
    Step,              // Game::step(a = Direction 1..4)
    PressReturn,       // Game::pressReturn(a = aligned 0/1) (seg4:01EA -> seg2:0BC3)
    EndTurn,           // Game::endTurn (the town dialog / card shop closed, seg2:1618)
    AnswerObstacle,    // Game::answerObstacle(a = yes 0/1) (seg2:24A6, text 600)
    DiscardForCard,    // Game::discardForCard(a = hand slot 0..7) (seg3:1057)
    PlayCard,          // Game::playCard(a = hand slot 0..7, b = target) (seg3:0E11)
    OpenCardWindow,    // Game::openCardWindow (ONFIELD "Karte einsetzen", seg4:0930 -> seg2:0B08)
    Invest,            // Game::invest(a = amount) (seg8:6FBF)
    DeclineInvestment, // Game::declineInvestment (seg8:714C)
    BuyProperty,       // Game::buyProperty(a = entry 0..9) (seg1:5583)
    SellProperty,      // Game::sellProperty(a = entry 0..9)
    ForcedSell,        // Game::forcedSell(a = town, b = entry 0..9) (seg1:57A4)
    BuyCard,           // Game::buyCard(a = card type) (seg3:47F1)
    SellCard,          // Game::sellCard(a = hand slot 0..7) (seg3:4912)
    SwitchDriver,      // Game::switchDriver(a = player slot) (menu 1066, seg2:5E93)
    RisikoPress,       // Game::risikoPress (seg7:6C0D CHANCE)
    RisikoStop,        // Game::risikoStop (seg7:6C0D STOP)
    CloseStatement,    // Game::statementFinish (STAT destroyed, seg1:972F)
    RequestDemoEnd,    // Game::requestDemoEnd (seg1:01D7 -> seg2:5CAD)
    TakeOverComputer,  // Game::takeOverComputer (seg1:01D7 -> seg1:0253)
};
constexpr int kCommandKinds = int(CommandKind::TakeOverComputer) + 1;
const char* commandKindName(CommandKind kind);

// The machine that runs the authority; its own players' commands carry this client.
constexpr int kHostClient = 0;
// Command::expectedRevision for Step, RisikoPress and RisikoStop only (stage A3b): an
// arrow held on a remote machine sends steps faster than the answers return, and a
// Risiko press counts when it arrives at the host (user decision 2026-12-01), whatever
// clock events came in between. The authority checks their phase and arguments anyway.
constexpr uint64_t kAnyRevision = UINT64_MAX;

struct Command {
    uint32_t session = 0;          // the game session the sender believes it is in
    uint64_t id = 0;               // unique per client; a repeated id is a duplicate
    uint64_t expectedRevision = 0; // the authority's revision the sender saw
    int client = kHostClient;      // the connection that sent it
    int slot = -1;                 // the player slot it acts for (0..7)
    CommandKind kind = CommandKind::Roll;
    int a = 0, b = -1;             // arguments, see CommandKind
};

// The host's clock steps (stage A3a): the Game calls no player sends, which the window
// makes when its presentation has reached their point. Each is a host event with a
// revision (Authority::clock); the window no longer calls them on the Game itself.
enum class ClockKind : uint8_t {
    FinishSpin,          // Game::finishSpin: the slot window has closed (seg2:6426 -> 66B9)
    SettleLastField,     // Game::settleLastField: the drawn vehicle stopped on its last field
    FlightReturn,        // Game::pressReturn(true): the Return Flugzeug posts (seg3:3361)
    AutoEndTurn,         // Game::endTurn: the stop's windows have closed (seg2:1618)
    TimeLimitSecond,     // Game::timeLimitSecond: one second of the TimeOut timer (seg2:3B0E)
    RisikoTick,          // Game::risikoTick: the Risiko loop's wait has passed (seg7:68C5)
    ComputerAdvance,     // Game::computerAdvance: one stage of a computer turn
    RunComputerTurn,     // Game::runComputerTurn: a whole computer turn (terminal mode)
    PressComputerCard,   // the computer's card press seg3:4161
    DropComputerCard,
    PressComputerTown,   // the computer's town plan seg1:49D4
    SkipComputerTown,
    CloseComputerTown,
    PressComputerShop,   // the computer's card shop plan seg3:4266
    SkipComputerShop,
    CloseComputerShop,
    PressComputerSale,   // the computer's forced sale seg1:50D1
    SkipComputerSale,
    CloseComputerSale,
    BalanceAnnounce,     // the year balance's show (seg8:8E38 / 913D / 9605, its end)
    BalanceSpeak,
    BalanceClose,
    BalanceFinish,
    ComputerCall,        // a player's Game call made for a computer by a window (`call`)
};
constexpr int kClockKinds = int(ClockKind::ComputerCall) + 1;
const char* clockKindName(ClockKind kind);

struct ClockStep {
    ClockKind kind = ClockKind::FinishSpin;
    // ComputerCall: the window's call (an offer's or STAT's timeout seg6:0FB4, the shop's
    // close, a computer's town dialog row): its kind and arguments as in Command.
    CommandKind call = CommandKind::Roll;
    int a = 0, b = -1;
};

} // namespace dtvr
