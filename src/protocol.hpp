// SPDX-License-Identifier: GPL-3.0-only
// The session protocol between host and clients (no SDL, no I/O; docs/architecture.md
// "Stand B1"). A frame is a 4-byte little-endian length (type byte + payload, at most
// kMaxFrameBytes) followed by a message type byte and the payload. Every field is bounded
// and validated when read; a frame with trailing or missing bytes is refused. Messages
// carry ids and numbers only (text numbers, fields, towns, card types, amounts), never data
// of the installation; player names are the only free text (UTF-8, bounded).
#pragma once

#include "authority.hpp"
#include "host_clock.hpp"
#include "public_state.hpp"
#include "rejoin.hpp"
#include "show_skip.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "announce_show.hpp"
#include "balance_follow.hpp"
#include "drago_vehicle.hpp"
#include "input_anchor.hpp"
#include "slot_timing.hpp"
#include "vehicle_anim.hpp"
#include "victory_follow.hpp"

namespace dtvr {

constexpr uint16_t kProtocolVersion = 32; // 2: lobby (B3), 3: Pending (B4a), 4: Mirror, Cues, 5: Pending.revision (B4b),
                                         // 6: Rejection::NetworkRule, 7: Show, SeatRequest,
                                         // 8: LobbySlotKind::Waiting, Lobby.resumed,
                                         // 9: PublicState with every hand (hands public),
                                         //    Notice.actor,
                                         // 10: Show.slot, SlotShow (a human's slot window),
                                         // 11: Input, InputDone (the input owner's window input),
                                         //     ViewPass (the owner's drive-on at a view point)
                                         // 12: Tick (the host window's frames and clocks)
                                         // 13: Input.window / control / w / h (a point
                                         //     relative to the window it hit)
                                         // 14: ComputerStep (a computer's window steps
                                         //     made by the host's window)
                                         // 15: Show.announceSeed (the light of the host's
                                         //     announcement), Show.ambient* (the host's
                                         //     ambient list), the mirror's roll undo flag
                                         // 16: Show.announceProgress (the host's
                                         //     announcement loop, followed by the clients)
                                         // 17: Show.announceProgress.talk / cue (the host
                                         //     loop's talk / cue answers, the poses)
                                         // 18: Show.balanceProgress (the host's year
                                         //     balance, followed by the clients)
                                         // 19: Show.finishPasses, Show.victoryActive /
                                         //     victoryProgress (finish and victory followed),
                                         //     Show.balanceProgress.ends (the input's order),
                                         //     Show.vehicleAnims (the vehicles' frame phase)
                                         // 20: Show.filmSerial / filmActive / filmFrames (the
                                         //     card films followed), Show.subtitle (the
                                         //     host window's SUBTITLE text)
                                         // 21: Show.computerClosed (the notices the host closed
                                         //     by seg6:0FB4's timeout, instead of their count
                                         //     Show.computerCloses), Show.cycleHeld /
                                         //     cyclePhase (the host's standing water cycle)
                                         // 22: Show.dragoAnim (Dr. Drago's frame phase),
                                         //     Show.labelTurn (the panel label's turn start)
                                         // 23: ViewPass.since (the owner's drive-on in time:
                                         //     the others drive the passes they missed)
                                         // 24: Show.lostSlots (a network player's lost
                                         //     connection: the game waits for the host)
                                         // 25: InputKind::MainMenu (the owner's MAIN1 ends:
                                         //     main_menu_follow.hpp, removed in 28)
                                         // 26: InputKind::PostedClose (the two VK_BACK the
                                         //     owner's settled forced sale posts, seg1:58A7)
                                         // 27: InputDone also back to the owner's machine,
                                         //     whose window waits for it like the host's
                                         // 28: the owner's MAIN1, save dialog, options and
                                         //     quit question shared (owner_windows.hpp):
                                         //     InputKind 6 is Options (was MainMenu),
                                         //     SaveLabels, Input.options / fromHost,
                                         //     InputWindow Options / Save
                                         // 29: Show.sceneNotice / sceneStart (the event scene
                                         //     the host's window plays and its start)
                                         // 30: InputKind::ShowSkip (the input owner's key
                                         //     or click on a show, taken by the host)
                                         // 31: Digest (the mirror's checksum per host
                                         //     revision), SnapshotRequest.resync (a client's
                                         //     mirror differed: mirror_check.hpp)
                                         // 32: Credential, RejoinChallenge / RejoinProof,
                                         //     JoinResult.refusal, Lobby.rejoined, RejoinView,
                                         //     SessionEnd
                                         //     (a lost network player takes his driver
                                         //     back: rejoin.hpp)
constexpr uint32_t kMaxFrameBytes = 256 * 1024; // a PublicState of the full map is about 20 KB
constexpr size_t kMaxNameBytes = 64;
constexpr size_t kMaxNotices = 256;

enum class MessageType : uint8_t {
    Hello = 1,
    Command = 2,
    Ack = 3,
    Event = 4,
    PresentationDone = 5,
    PublicSnapshot = 6,
    Notices = 7,
    SnapshotRequest = 8,
    JoinResult = 9,
    Lobby = 10,
    Pending = 11,
    Mirror = 12,
    Cues = 13,
    Show = 14,
    SeatRequest = 15,
    SlotShow = 16,
    Input = 17,
    InputDone = 18,
    ViewPass = 19,
    Tick = 20,
    ComputerStep = 21,
    Digest = 22,
    Credential = 23,
    RejoinView = 24,
    RejoinChallenge = 25,
    RejoinProof = 26,
    SessionEnd = 27,
};

// The first message both ways: what must match before a game (protocol, rules, save
// format, the edition by its rally.exe hash and the board / town data fingerprint).
struct HelloMessage {
    uint16_t protocol = kProtocolVersion;
    uint16_t rules = 0;
    uint16_t saveFormat = 0;
    std::array<uint8_t, 32> exeSha256{};
    uint64_t dataFingerprint = 0;
    std::string name; // the player's name, UTF-8
};
struct CommandMessage { Command command; };
struct AckMessage {           // the answer to a Command (accepted or refused with its reason)
    int client = 0;
    uint64_t id = 0;
    CommandResult result;
};
struct EventMessage {         // one change of the host's game, in revision order
    LogEntry entry;
    int32_t result = 0;       // the Game call's result (a clock step's ClockEvent::result)
};
struct PresentationDoneMessage { PresentationDone done; };
struct PublicSnapshotMessage {
    uint64_t revision = 0;
    std::optional<PublicState> state; // always set in a decoded message
};
struct NoticesMessage { std::vector<Notice> notices; }; // already filtered for the recipient
// `resync` (protocol 31): the client's mirror differed from the host's digest
// (DigestMessage): only its PublicState and mirror are sent again, no show, no messages.
struct SnapshotRequestMessage {
    uint64_t lastRevision = 0;
    bool resync = false;
};
// The host's answer to a joiner's Hello: refused (with the reason, German, for the
// joiner's lobby) or accepted after the host confirmed him; `peer` is his number.
struct JoinResultMessage {
    bool accepted = false;
    int peer = 0;
    std::string reason; // UTF-8, at most kMaxReasonBytes
    // Protocol 32 (recomp): why a running game refused a rejoin (the joiner forgets a
    // credential that will never take a driver back).
    RejoinRefusal refusal = RejoinRefusal::None;
};
// The lobby as the host shows it, to every accepted peer after each change (stage B3).
// Waiting (recomp, protocol 8): a reopened network game's slot that waits for the network
// player saved on it (its name in LobbySlot::name).
enum class LobbySlotKind : uint8_t { Open, HostHuman, Remote, Computer, Waiting };
struct LobbySlot {
    LobbySlotKind kind = LobbySlotKind::Open;
    int peer = 0;     // Remote: the peer playing it
    std::string name; // UTF-8, at most kMaxNameBytes
};
struct LobbyMessage {
    int you = 0; // the recipient's peer number
    std::array<LobbySlot, 8> slots{};
    bool started = false;
    bool resumed = false; // recomp (protocol 8): a saved network game reopened by the host
    bool rejoined = false; // recomp (protocol 32): the recipient took his lost driver back
};
// Protocol 32 (recomp, rejoin.hpp): the host's credential for the recipient's driver, sent
// when the game starts (before the Lobby saying so). The joiner keeps it (rejoin_store.hpp)
// and uses it only to answer that game's challenge; the token is never sent back.
struct CredentialMessage {
    uint64_t session = 0;
    int slot = 0;
    RejoinToken token{};
};
// Protocol 32 (recomp, rejoin.hpp): a running game's answer to a joiner's Hello, once per
// connection: its session and a fresh random nonce. A lobby never sends it.
struct RejoinChallengeMessage {
    uint64_t session = 0; // never 0
    RejoinNonce nonce{};
};
// The joiner's answer: his driver and HMAC-SHA256(token, nonce || session || driver)
// (rejoinProof), or none (`present` false: no credential for that session).
struct RejoinProofMessage {
    bool present = false;
    int slot = 0;
    RejoinProof proof{};
};
// Protocol 32 (recomp): the host ends the network game for good (its user left it), on the
// running session's connections only: the joiners forget their stored credentials.
struct SessionEndMessage {};
// Protocol 32 (recomp): a rejoined player's window runs (its SnapshotRequest); sent to every
// client before the state that follows it. The host window's windows of the stop that open
// from the game's state at most once (the town dialog, the card shop) and its slot window:
// the rejoined window opens only those the host shows (the others were closed here before he
// was back); the other windows close the rejoined player's own windows that they show (their
// local selections are not in the state) so they open again as his new window opens them.
constexpr uint8_t kRejoinTown = 1, kRejoinShop = 2, kRejoinSlot = 4, kRejoinWindows = 7;
struct RejoinViewMessage {
    int slot = 0;        // the rejoined driver
    uint8_t windows = 0; // kRejoin* bits: shown by the host's window now
};
constexpr size_t kMaxReasonBytes = 128;
// The host waits for the recipient's view before a clock step (HostClock, network policy):
// the recipient answers PresentationDone{pending} when its window has reached the step.
struct PendingMessage {
    uint64_t pending = 0;
    ClockKind kind = ClockKind::FinishSpin;
    uint64_t revision = 0; // the host's revision when the step was proposed
};
// The recipient's mirror of the host's game (SnapshotCodec::encodeFor): what its game
// window shows. The text is checked when the client applies it (SnapshotCodec::decode).
struct MirrorMessage {
    uint64_t revision = 0;
    std::string text; // printable ASCII lines
};
// The sounds, card films and music cues the host's game made since the last message
// (public, like the card films of the hotseat game: user decision 2026-12-01).
struct CuesMessage {
    std::vector<SoundCue> sounds;
    std::vector<FilmCue> films; // `sound` from filmSound(film) when decoded
    std::vector<std::string> music;
};
constexpr size_t kMaxCues = 256;
// RECOMP (protocol 31): the checksum of the mirror the host sent the recipient at `revision`
// (mirrorDigest of its text, mirror_check.hpp), sent with the host's next frame. The
// client compares it with its own mirror's (SnapshotCodec::hash) and asks for a resync
// when they differ.
struct DigestMessage {
    uint64_t revision = 0;
    uint64_t digest = 0;
};
// A card film's frames shown: an FLC holds at most 65,535 frames (uint16 header field),
// a cue at most 100 loops (the Cues decoder).
constexpr int32_t kMaxFilmFrames = 65535 * 100;
// RECOMP: the host's skippable presentations (the stage announcement ZIEL, the finish ZIEL,
// the year balance BILANZ): how many of each the host's window started since the network
// game began (the "serials", counted the same way by every window) and whether the last one
// still runs. The host's window is the timing source: a client ends its own
// one the host has passed (skipped or ended), and does not start it then (skipping is the
// host's and applies to all, user decision 2026-12-01).
//
// RECOMP (protocol 10): `slot` is the slot window of the current spin as its player's
// window plays it (src/slot_timing.hpp): the host's own, or the one a network player
// reported (SlotShowMessage), so every window shows the same spin.
struct ShowState {
    int32_t announceSerial = 0, finishSerial = 0, balanceSerial = 0;
    bool announceActive = false, finishActive = false, balanceActive = false;
    SlotShow slot;
    // Protocol 11: the map view of the host's window (DS:956A / 9568, the current player's
    // zoom +0x15): the one screen's view, which every client's window shows.
    int32_t viewX = 0, viewY = 0;
    bool viewZoom = false;
    // The host window's clock (ms) when sent: the water cycle (seg5:3BB9, every 50 ms) of a
    // client's window runs on it. Not compared: it is not a reason to send.
    uint32_t clockMs = 0;
    // The computer's window operations the host's window has made in the network game: a
    // client makes its own only up to this count (the same steps, the host's timing).
    uint32_t computerOps = 0;
    // The host's [Setup] Views and Animations: the view points stop a human's vehicle
    // (seg2:1DE2) and the map's animations run as on the one screen (round mp-net-hotseat:
    // a client with Views off drove past the view point the host's vehicle stopped at, and
    // the host's Return was refused there for ever).
    bool views = false, animations = false;
    // Protocol 15: the light generator's seed of the host window's last announcement
    // (StageView::lightSeed): a client's light jumps over the same towns (seg7:3D75).
    uint32_t announceSeed = 0;
    // Protocol 15: the host window's ambient animation list (GameScreen::ambientOrigin): the
    // view's tile origin and the host clock of the pass it started from.
    int32_t ambientX = -1, ambientY = -1;
    uint32_t ambientSince = 0;
    // Protocol 16: the host window's running announcement loop (StageView::progress): a
    // client's loop leaves its states at the host's passes and makes no pass ahead of it;
    // protocol 17: with its talk / cue answers (the show master's poses).
    AnnounceProgress announceProgress;
    // Protocol 18: the host window's running year balance (BalanceView::progress): a client's
    // show makes the host's passes with its device answers and input (balance_follow.hpp).
    BalanceProgress balanceProgress;
    // Protocol 19: the passes of the host window's running finish (FinishView::passes) and its
    // victory (VictoryView::progress): a client's makes the host's passes, none of its own.
    int32_t finishPasses = 0;
    bool victoryActive = false;
    VictoryProgress victoryProgress;
    // Protocol 19: every vehicle's animation as the host's window drew it last
    // (GameScreen::vehicleAnimations): a client's vehicle of the same key runs its frames in
    // the host's phase.
    std::array<VehicleAnimState, kPlayerSlots> vehicleAnims{};
    // Protocol 20: the card films (FLIC, seg7:62AA) the host's window started in the network
    // game, whether the last one still runs and its frames shown (FilmView::frames): a
    // client's film shows the host's frames and ends with the host's.
    int32_t filmSerial = 0;
    bool filmActive = false;
    int32_t filmFrames = 0;
    // Protocol 20: the text id the host window's SUBTITLE shows (0 none, seg6:6596): a
    // client's shows it instead of polling its own voice device.
    uint16_t subtitle = 0;
    // Protocol 21 (replaces protocol 7's count): the notices (Notice::seq) the host's window
    // closed by seg6:0FB4's timeout (a computer's, 2500 ms), the last kMaxComputerClosed in
    // increasing order. A client closes its own message when it is one of them, not on its
    // own clock and whatever its mirror's current player is by then (round mp-net-parity5:
    // a computer's last message of its turn stayed open when the mirror had moved on).
    static constexpr size_t kMaxComputerClosed = 32;
    std::vector<int32_t> computerClosed;
    bool closedByHost(int32_t seq) const {
        for (int32_t s : computerClosed)
            if (s == seq) return true;
        return false;
    }
    // Protocol 21: the host window's water cycle stands (seg5:3C56(0) while OUTLINE, ZIEL,
    // SIEG or BILANZ exist) at `cyclePhase` (0..9): a client's shows that phase then, however
    // late its own window opens or starts the show.
    bool cycleHeld = false;
    int32_t cyclePhase = 0;
    // Protocol 22: Dr. Drago's frames as of the animation pass the host window's records last
    // changed at (GameScreen::dragoAnimation): a client running the same records takes them.
    DragoAnimState dragoAnim;
    // Protocol 22: the turn whose start set the host window's panel field label (seg2:048A;
    // GameScreen::labelTurn, -1 none yet): a client sets its own for a turn only after it.
    int32_t labelTurn = -1;
    // Protocol 24 (round mp-net-parity8): the slots whose network player's connection is gone
    // while the host has not answered (NetHostSession::lostSlots, bit per slot): a client shows
    // that the game waits for the host's answer (LobbyScreen::openPause without the answers).
    uint8_t lostSlots = 0;
    // Protocol 29 (round mp-net-parity13, tester audit 5: a client's rain / snow scene one pass
    // behind the host's): the notice (Notice::seq, -1 none) whose event scene (seg8:6E0F, before
    // its message) the host's window started last, and the host's scene clock (sceneNow) at its
    // start. A client's scene of that notice counts its passes from there, whichever host frame
    // its own message came to the front in.
    int32_t sceneNotice = -1;
    uint32_t sceneStart = 0;
    bool operator==(const ShowState& o) const {
        return announceSerial == o.announceSerial && finishSerial == o.finishSerial
               && balanceSerial == o.balanceSerial && announceActive == o.announceActive
               && finishActive == o.finishActive && balanceActive == o.balanceActive && slot == o.slot
               && viewX == o.viewX && viewY == o.viewY && viewZoom == o.viewZoom && computerOps == o.computerOps && views == o.views
               && animations == o.animations && computerClosed == o.computerClosed && announceSeed == o.announceSeed
               && ambientX == o.ambientX && ambientY == o.ambientY && ambientSince == o.ambientSince
               && announceProgress == o.announceProgress && balanceProgress == o.balanceProgress
               && finishPasses == o.finishPasses && victoryActive == o.victoryActive
               && victoryProgress == o.victoryProgress && vehicleAnims == o.vehicleAnims
               && filmSerial == o.filmSerial && filmActive == o.filmActive && filmFrames == o.filmFrames
               && subtitle == o.subtitle && cycleHeld == o.cycleHeld && cyclePhase == o.cyclePhase
               && dragoAnim == o.dragoAnim && labelTurn == o.labelTurn && lostSlots == o.lostSlots
               && sceneNotice == o.sceneNotice && sceneStart == o.sceneStart;
    }
    bool operator!=(const ShowState& o) const { return !(*this == o); }
    // The host's window is done with the presentation of `serial` (or has not shown it and
    // will not: a later one started).
    static bool passed(int32_t hostSerial, bool hostActive, int32_t serial) {
        return hostSerial > serial || (hostSerial == serial && !hostActive);
    }
    // A client's window has the next presentation to start (its game's serial changed) and
    // has counted `own`. Several may fall into one state the host sent, so the client follows
    // the host's count: when the host is ahead it shows the host's running one (start, the
    // count becomes the host's) or none (the host is done: skip, the host's count); otherwise
    // it starts the next (own + 1). Returns {start, the count after it}; it cannot drift.
    struct Follow { bool start; int32_t count; };
    static Follow follow(int32_t hostSerial, bool hostActive, int32_t own) {
        if (hostSerial > own) return {hostActive, hostSerial};
        return {true, own + 1};
    }
};
struct ShowMessage { ShowState show; };
// RECOMP: a confirmed joiner asks the host for a driver in the lobby (user decision
// 2026-12-02); the host's LobbyHost decides (an open or computer slot, before the start).
struct SeatRequestMessage { int slot = 0; };
// RECOMP: a network player's slot window of his own spin (its events, SlotShow), sent to
// the host when they change and before a CancelRoll, so the host's view has them.
struct SlotShowMessage { SlotShow slot; };
// RECOMP (protocol 11, user goal 2026-12-02: the network game is the hotseat screen): one
// key or button of the input owner — the human whose input rally.exe takes at that moment
// (seg1:00D2 drops everyone else's) — into the game window, sent before his window handles
// it; the host relays it to every other machine, whose windows handle it the same way.
// Motion: the owner's mouse position (user decision 2026-12-02: what reacts to the mouse's
// position — menu focus, the steering cross — behaves the same; the cursor stays local).
// Protocol 13: a point is sent relative to the window it is in (input_anchor.hpp: `anchor`,
// `window`, `control`, the reference size `w` x `h`, the sender's original canvas width
// `base`) and placed through the receiver's own layout, so each machine may have its own
// canvas (resolution, widescreen).
// Protocol 26: PostedClose, the two VK_BACK the settled forced sale posts to its dialog
// (seg1:58A7 / 58BB) on the owner's machine, in his stream (`key` 0); no event of its own.
// Protocol 28 (round mp-net-parity12, user decision 2026-12-09; owner_windows.hpp): the owner's
// MAIN1 and what it opens are shown on every machine. Options (`key` 0, no event): his options
// window opened again with the switches in `options` (after a change in his recomp menu);
// SaveLabels (the host's only, `key` the mask of the other editions' slots): the nine slot
// labels of his save dialog in `texts`, which the others show in theirs.
// Protocol 30 (user decision 2026-12-09): ShowSkip, the input owner's key (`key`, `repeat`) or
// mouse button (`button`, `key` 0) on a show (stage announcement, finish, year balance,
// victory: show_skip.hpp), `x` the show (SkipShow) and `y` its count (ShowState's serial, 0
// for the victory). The host's window takes it as his key or click only while that show runs.
enum class InputKind : uint8_t { KeyDown, KeyUp, ButtonDown, ButtonUp, Wheel, Motion, Options, PostedClose, SaveLabels,
                                 ShowSkip };
constexpr uint8_t kInputKinds = 10;
constexpr size_t kSaveLabels = 9;          // the save dialog's slots (save_slots.hpp kSaveSlots)
constexpr size_t kMaxSaveLabelBytes = 256; // a description is cut at 79 characters (seg8:BD58)
// Motion: `button` is the held buttons' mask (SDL_BUTTON_LMASK .. X2MASK: bits 0-4).
constexpr uint8_t kMotionButtons = 31;
struct InputMessage {
    int slot = 0;              // the owner's slot
    InputKind kind = InputKind::KeyDown;
    int32_t key = 0;           // SDL keycode (keys)
    uint16_t mod = 0;          // key modifiers
    bool repeat = false;       // an auto-repeated key
    uint8_t button = 0, clicks = 0; // mouse button and click count
    int32_t x = 0, y = 0;      // the point by `anchor` (buttons, motion); the wheel's steps
    InputAnchor anchor = InputAnchor::Canvas;
    InputWindow window = InputWindow::None; // the window the point is in
    uint8_t control = 0;       // Control: its hit-test rectangle
    uint16_t base = 640;       // the sender's original canvas width
    uint16_t w = 0, h = 0;     // Window / Edge / Control: the sender's rectangle's size
    // The owner window's presentation point when it took the input: the game's revision it
    // showed, the field its current vehicle was drawn on and whether it moved, the message
    // in front (Notice::seq, -1 none). Another window replays the input only once its own
    // presentation has reached that point, so the key meets the same state.
    uint64_t revision = 0;
    int32_t field = -1;
    bool moving = false;
    int32_t notice = -1;
    // Protocol 28: the owner's eight OPTION switches (packSwitches, settings.hpp), shown when
    // his input opens his options window elsewhere; whether his machine is the host (MAIN1's
    // "Spiel speichern" / "Neues Spiel" are the host's); SaveLabels' labels.
    uint16_t options = 0;
    bool fromHost = false;
    std::vector<std::string> texts;
    bool operator==(const InputMessage& o) const {
        return slot == o.slot && kind == o.kind && key == o.key && mod == o.mod && repeat == o.repeat
               && button == o.button && clicks == o.clicks && x == o.x && y == o.y && anchor == o.anchor
               && window == o.window && control == o.control && base == o.base && w == o.w && h == o.h && revision == o.revision
               && field == o.field && moving == o.moving && notice == o.notice && options == o.options
               && fromHost == o.fromHost && texts == o.texts;
    }
};
// A window at point `here` has reached the owner's point of `input`: its game is that
// revision (or later: it cannot go back), the same message is in front (or a later one)
// and, when the owner's vehicle stood, this one stands on the same field.
inline bool inputPointReached(const InputMessage& input, const InputMessage& here) {
    if (here.revision != input.revision) return here.revision > input.revision;
    if (here.notice != input.notice) return input.notice >= 0 && here.notice > input.notice;
    if (!input.moving && (here.moving || here.field != input.field)) return false;
    return true;
}
// The owner's window has handled the input before it (and sent its commands): the other
// windows wait until their game has `revision` (the host's, filled in when it relays).
// RECOMP: the owner's vehicle drove on from the view point (x, y) in turn `turn`: the key
// that does it (DS:A77A, seg2:1DE2) came at his window's timing; the others follow.
// Protocol 23: `since` is the owner's presentation time (ms) from which his drive counted the
// passes of the frame it drove on in; a window that learns of it later drives the passes it
// missed, so that the vehicle is where the owner's is at the same presentation time.
struct ViewPassMessage {
    int32_t turn = 0, x = 0, y = 0;
    uint32_t since = 0;
};
struct InputDoneMessage {
    int slot = 0;
    uint64_t revision = 0;
};

// RECOMP (protocol 12, round mp-net-hotseat3): the host window's frame. The host sends one
// at the start of every frame (`events` false; its window clock and the presentation clocks
// the frame's drive, slot window and animations run on) and one before the frame's input
// (`events` true): every message between belongs to that part of that frame. A client's
// window takes a host frame kPresentationDelayMs after the host made it, the part before the
// input before its own frame logic, the input part where its own input would come — so its
// window passes through the host window's frames in the host's cadence, a constant delay
// behind (docs/architecture.md "One presentation timeline").
struct TickMessage {
    uint32_t hostMs = 0;          // the host window's clock at the frame's start (SDL ticks)
    uint32_t presentationMs = 0;  // GameScreen::presentationNow (the drive, the slot window)
    uint32_t sceneMs = 0;         // GameScreen::sceneNow (the event scenes, vehicle frames)
    bool events = false;          // the marker before the frame's input
    bool operator==(const TickMessage& o) const {
        return hostMs == o.hostMs && presentationMs == o.presentationMs && sceneMs == o.sceneMs && events == o.events;
    }
};

// RECOMP (protocol 14, round mp-net-computer-catchup): a computer's window step made by the
// host's window (docs/architecture.md "Network game equal to hotseat"): its ONFIELD closed
// (seg4:0B76), the card press seg3:4161 with the target choice seg2:5546, the town plan
// seg1:49D4, the card shop seg3:4266 and the forced sale seg1:50D1. A client opens these
// windows and makes each step when it comes; the computers' plans never reach it.
enum class ComputerWindow : uint8_t { Menu, Card, Target, Town, Shop, Sale };
constexpr uint8_t kComputerWindows = 6;
// `op`: 0 opens the window (Card, Town, Shop, Sale); Menu 1 closes ONFIELD; Card 1 the focus
// (seg3:41DA), 2 Space (seg3:41F0); Target 1 the close (seg2:5580); Town, Shop and Sale the
// TownReplayOp / CardShopOp / ForcedSaleOp kind.
constexpr uint8_t kComputerStepOpen = 0;
constexpr uint8_t kComputerStepMaxOp[kComputerWindows] = {1, 2, 1, 9, 5, 7};
constexpr uint8_t kStepActed = 1;  // the key reached a row / card (a purchase or sale was tried)
constexpr uint8_t kStepResult = 2; // the host's result of it (Plopp02 or Zaehler2)
constexpr uint8_t kStepExtra = 4;  // Card Space: the discard's drop; Sale: the lock lifted;
                                   // Shop: the hand is empty after the sale; Town open: no cards
constexpr uint8_t kStepFlags = 7;
struct ComputerStepMessage {
    ComputerWindow window = ComputerWindow::Menu;
    uint8_t op = 0;
    // The op's value (the item, row, hand slot, card; Card open: the card window's mask;
    // Town open: the town; Sale open: the player; Card Space: the target choice's candidates
    // as a bit mask, 0 none).
    int32_t value = -1;
    // The window's count after the step (rows, cards), -1 none; Card Space: the target.
    int32_t aux = -1;
    uint8_t flags = 0;
    bool operator==(const ComputerStepMessage& o) const {
        return window == o.window && op == o.op && value == o.value && aux == o.aux && flags == o.flags;
    }
};

using Message = std::variant<HelloMessage, CommandMessage, AckMessage, EventMessage, PresentationDoneMessage,
                             PublicSnapshotMessage, NoticesMessage, SnapshotRequestMessage, JoinResultMessage,
                             LobbyMessage, PendingMessage, MirrorMessage, CuesMessage, ShowMessage,
                             SeatRequestMessage, SlotShowMessage, InputMessage, InputDoneMessage,
                             ViewPassMessage, TickMessage, ComputerStepMessage, DigestMessage,
                             CredentialMessage, RejoinViewMessage, RejoinChallengeMessage, RejoinProofMessage,
                             SessionEndMessage>;

class ProtocolCodec {
public:
    // The whole frame (length prefix included). Throws std::length_error when the message
    // would exceed kMaxFrameBytes or a field its bound (a host bug, never input).
    static std::vector<uint8_t> encode(const Message& message);
    // One frame's body (type byte and payload, without the length prefix). `board` and
    // `towns`: the installation's data a PublicState refers to and is bounded by (fields,
    // towns, the 256 x 256 map). False with `error` on any invalid field.
    static bool decode(const std::vector<uint8_t>& body, const Board& board, const std::vector<Town>& towns,
                       Message& out, std::string& error);

    // Hello of this installation.
    static HelloMessage hello(const Board& board, const std::vector<Town>& towns, Edition edition,
                              const std::string& name);
    // Whether a peer's Hello matches ours (empty) or why not (German, for the lobby).
    static std::string mismatch(const HelloMessage& mine, const HelloMessage& theirs);

private:
    static void writeState(std::vector<uint8_t>& out, const PublicState& s);
    static bool readState(const uint8_t*& p, const uint8_t* end, const Board& board, PublicState& s);
    static void writeNotice(std::vector<uint8_t>& out, const Notice& n);
    static bool readNotice(const uint8_t*& p, const uint8_t* end, Notice& n);
};

// Splits a byte stream into frame bodies. A length of 0 or above kMaxFrameBytes is an
// error that ends the stream (the connection is to be closed).
class FrameReader {
public:
    void push(const uint8_t* data, size_t size);
    // The next complete body, if any; false in `ok` after a bad length.
    std::optional<std::vector<uint8_t>> next(bool& ok);
    bool failed() const { return failed_; }
    size_t buffered() const { return buffer_.size() - offset_; }

private:
    std::vector<uint8_t> buffer_;
    size_t offset_ = 0;
    bool failed_ = false;
};

// UTF-8 without overlong forms or surrogates (names).
bool validUtf8(const std::string& text);

} // namespace dtvr
