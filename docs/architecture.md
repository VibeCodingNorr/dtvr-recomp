# Native game architecture and modernization

Status: agreed direction and implementation requirements. The simulation boundary,
editions, native saves and parts of the usability scope exist (see the README
status table); multiplayer, replays and the optional graphics effects do not.
Original game behavior remains the reference; preserve evidence and label
deliberate changes.

## Simulation boundary

Keep simulation independent of SDL, rendering, audio, input devices and network
transport. Parsing original formats produces validated data consumed by the game.
Local input, AI and remote input submit the same explicit game commands. A single
authority validates commands, advances state and emits ordered game events.

Model commands around recovered rules, such as choosing a route or buying a
property. Do not define guessed gameplay semantics before inspecting the original.
Presentation consumes state and events; animation completion must not determine
simulation results. Use stable entity and player identifiers rather than pointers
or renderer objects in saved state or messages.

The authority owns random outcomes and gameplay deadlines. Persist random state
and its algorithm/version along with the game state. Use simulation time or
explicit authority events for deadlines, never client animation timing. Log
resolved outcomes so replay need not depend on an unspecified platform RNG.

## Editions and languages

Two editions are supported: the German retail edition and, since round E2, the
US English retail edition ("Dr. Drago's Madcap Chase"). The runtime and the
installer identify them through explicit edition profiles (`src/edition.hpp`,
`tools/editions.py`); saves record their edition (format 8) and, since round E3,
live in a save directory per edition. Blue Byte's official English demo is
recognised and refused (user decision 2026-11-26).
Verified fingerprints, resource differences and the engine handoff are recorded
in [media variants](media-variants.md).

Treat executable edition, original-data identity and presentation language as
explicit information. Identify supported editions by verified EXE hashes and
validate their required resource layout. An ISO and a complete original program
directory are alternative sources; directory import records per-file SHA-256
hashes. A matching executable alone does not establish asset completeness.

For English support, load the original English text, art, town names and subtitle
resources through an explicit profile rather than substituting German filenames.
Compare gameplay tables and executable rules before declaring simulation
compatibility. Share simulation rules where evidence establishes equivalence;
represent confirmed edition differences explicitly instead of guessing them.
Enabling a further profile requires native smoke checks and validation of a
complete human turn using that edition's original data.

## Multiplayer

Not playable yet. By user decision (2026-11-26) multiplayer work started after the
port of the original game was complete (2026-12-01, LAN first); stage A1 below exists,
the rest of this section is the plan.

One host owns the authoritative state. Clients send commands, not replacement
states, random outcomes or account balances. The host checks sender ownership,
current turn, phase and action legality before applying a command.

Commands carry a session identifier, unique command identifier and expected state
revision. Responses acknowledge acceptance or rejection; accepted events have
monotonically increasing revisions. Duplicate commands must not apply twice.
Clients can request a fresh snapshot if revisions are missing or inconsistent.
Network messages need explicit size limits and validated fields.

Player slots and connections are separate: several local hotseat players can
share one client, alongside remote players and AI slots. Local play uses the same
authority boundary without requiring a network socket.

### Delivery order

1. Recover a complete human turn and make its state serializable. Saves exist
   (docs/save-format.md); the command boundary with revisions exists (stage A1 below)
   but the game window does not use it yet; a snapshot of every phase for the network
   does not exist.
2. Add a host/join lobby over LAN with direct address entry and explicit player
   slot assignment. Later add discovery and local-machine naming.
3. Add reconnect using session identity, a reconnect credential and an authoritative
   snapshot (done, protocol 32: "Network game: rejoining after a lost connection" below).
   Pause on player disconnect by default; AI replacement is an explicit
   host decision. Agree a deadline policy before timed multiplayer is enabled.
4. Support saved multiplayer sessions, preserving slot ownership and rules.
5. Extend transport to Internet play through a host code (user decision
   2026-11-26, a plan): the host gets a short code from the recomp menu and joiners
   enter it; both sides connect outbound over WebSocket to a small relay that only
   forwards messages within a room (no game logic, no original data, no accounts,
   rooms expire). The host stays authoritative and approves every joiner. LAN and
   direct IP use the same protocol; the relay source is to be published under
   GPL-3.0-only for self-hosting. Who operates a default relay instance, the
   network library and the relay limits are still open decisions.

Match protocol version, ruleset version and a manifest of gameplay-relevant data
before starting. Allow local cosmetic settings to differ. Keep transport separate
so Internet support does not require rewriting the recovered game rules.
Host migration, matchmaking, accounts and a public server browser are deferred.
Host disconnection initially ends the connection; a persisted session enables
manual recovery, not automatic host migration.

### Stand A1 (2026-12-01): command vocabulary and authority, no sockets

`src/command.hpp` lists the commands, `src/authority.hpp` checks and applies them (both
without SDL). A `Command` carries session, id (unique per client), expected revision,
client (the connection; `kHostClient` = 0 is this machine), slot and two arguments.
`Authority` wraps the `Game` the presentation owns and keeps a slot table (open, local
human, remote human, computer and the owning client; built from the status bytes, a
Steuerlos driver counted with the status saved in DS:10). `submit` checks in this order:
session, duplicate `(client, id)` (ids increase per client; the answers of the last 64
are returned again, nothing applies twice; an older id is refused as `OldId`), expected
revision = current revision, slot = the acting slot DS:94E2 (`Game::escapePlayer`: the
current player, during STAT its player), sender = that slot's owner (Mitspieler, the
takeover and the demo end only from the host's client, `HostOnly`: user decision
2026-12-01; there is no demo end in a network game, a demo has no human), a human slot not driven by the computer (seg1:00D2 drops human input
while the status byte is 2, `src/input_filter.hpp`), phase and argument ranges; then it
calls the same `Game` method as the window. An accepted command raises the revision by
one. Where a `Game` method refuses without changing anything the command is rejected
(`RefusedByRules`), also a `step` that changes nothing (`Game::stepRefusedQuietly`: no
road, the allowance used up, the wrong key at a barrier); `step`, `pressReturn`,
`endTurn`, `answerObstacle`, `playCard` and `openCardWindow` can otherwise change the
state while returning false and are accepted with the method's result. Arguments have
upper bounds (hand slot, entry, town, card type, a target of -1 up to the larger of
eight slots and the town count). A command refused for its phase clears the viewer log
`Game::messages` when its method would have done so before its own checks. Every phase rejection lies where the window's call would have changed
nothing, except two gates the window applies itself: `OpenCardWindow` only in phase
Roll (ONFIELD, seg4:0930) and `RequestDemoEnd` only when `computerEscapeAction` says
so. Rules, random order, `kRulesRevision` and `kSaveFormat` are unchanged;
`tests/authority_test.cpp` plays scripted games (14 seeds, three slot set-ups, the
window's spin, arrival and STAT modes) through the authority and directly and compares
`SaveCodec::encode` after every command and clock step, and checks every kind for a
valid command, wrong sender, wrong phase, duplicate and stale revision.

Commands (human input) and their callers at A1 (line numbers of `a3d7f61`), which A2
routes through the authority:

| Kind | `Game` call | Callers today |
| --- | --- | --- |
| Roll | `roll` | game_window.cpp:459 (menu 1030), 190 (`--roll`); play_view.cpp:100; main.cpp:481 |
| CancelRoll | `cancelRoll(reelsDrawn)` | game_window_input.cpp:252 (`reelsDrawn` from the slot animation) |
| Step | `step(d)` | play_view.cpp:94 via `PlayView::handleKey` from game_window_input.cpp:119, 551 and the held arrow game_window_frame.cpp:61, 415 |
| PressReturn | `pressReturn(aligned)` | game_window_input.cpp:490; play_view.cpp:104 |
| EndTurn | `endTurn` | game_window_dialogs.cpp:163, 285, 296; play_view.cpp:105 |
| AnswerObstacle | `answerObstacle(yes)` | game_window_input.cpp:428 |
| DiscardForCard | `discardForCard(slot)` | game_window_dialogs.cpp:205; play_view.cpp:134 |
| PlayCard | `playCard(slot, target)` | game_window_dialogs.cpp:108 (Nägel), 120 (Flugzeug), 144 (target), 224; play_view.cpp:93, 138, 143, 145, 146 |
| OpenCardWindow | `openCardWindow` | game_window.cpp:461 |
| Invest / DeclineInvestment | `invest(amount)` / `declineInvestment` | game_window_dialogs.cpp:17 / 18; play_view.cpp:107 / 108 |
| BuyProperty / SellProperty | `buyProperty` / `sellProperty(entry)` | game_window_dialogs.cpp:277; play_view.cpp:139; game_window_computer_town.cpp:72-73 (a human who took over moved the row) |
| ForcedSell | `forcedSell(town, entry)` | game_window_dialogs.cpp:283; game_window_computer_sale.cpp:72 (after a takeover) |
| BuyCard / SellCard | `buyCard(type)` / `sellCard(slot)` | game_window_dialogs.cpp:160; play_view.cpp:116, 136; game_window_computer_shop.cpp:71 (after a takeover) |
| SwitchDriver | `switchDriver(player)` | game_window_dialogs.cpp:141 |
| RisikoPress / RisikoStop | `risikoPress` / `risikoStop` | game_window_dialogs.cpp:92; play_view.cpp:98 / 99 |
| CloseStatement | `statementFinish` | game_window_statement.cpp:40 (a human closes STAT) |
| RequestDemoEnd / TakeOverComputer | `requestDemoEnd` / `takeOverComputer` | game_window_input.cpp:374 / 383 (seg1:01D7) |

Clock steps, still direct calls (stage A3; they do not raise the revision yet):
`finishSpin` (game_window_frame.cpp:51), `settleLastField` (frame.cpp:61), the
Flugzeug Return `pressReturn` after the balloon (frame.cpp:67), the automatic
`endTurn` once no dialog is open (frame.cpp:384), `timeLimitSecond` (frame.cpp:394),
`risikoTick` (risiko_ticker.hpp:26 from play_view.cpp:162), `computerAdvance` /
`runComputerTurn` (play_view.cpp:157 / 159 from frame.cpp:372), the computer replays
`pressComputerCard` / `dropComputerCard` (game_window_computer.cpp:35-89),
`press/skip/closeComputerTown` (game_window_computer_town.cpp), `...Shop`
(game_window_computer_shop.cpp), `...Sale` (game_window_computer_sale.cpp), the year
balance's `balanceAnnounce` / `balanceSpeak` / `balanceClose` / `balanceFinish`
(frame.cpp:308-336), a computer's STAT closing itself (`statementFinish` after the
wait, game_window_statement.cpp:23-40) and the window's decline of a computer's
investment offer. Session operations outside the command set: new game
(`PlayView::newGame`, play_view.cpp:16), loading (`SaveCodec::decode` +
`resumeLoaded`, save_slots.cpp:259-281), the rule-relevant settings
`setTimeLimit` (frame.cpp:388, every frame), `setMapCanvas`, `setComputerExtraCards`,
`setAirports`, `setColorcycle`, `setDemo` (game_window.cpp:87-95, 314, 453-454;
game_window_input.cpp:272) and the flow switches (game_window.cpp:132-140), and the
developer options `triggerEvent` / `startDrago` (game_window.cpp:191-194).

### Stand A2 (2026-12-01): the game window and `--play` send commands

`PlayView` owns the `Authority` over its `Game` (session 1, rebuilt slot table after a new
game, `PlayView::newGame`, and at every game start, `GameWindow::startGame`, which
follows each load) and a `LocalInput` (`src/local_input.hpp`, no SDL): every human slot
and every computer belongs to `kHostClient`. Every call of the table above now goes
through `LocalInput::act`, which submits the command while a human acts (or for the
takeover and the demo end) and returns the old call's result (accepted and the method's
true). While the computer drives the acting slot the same call comes from a computer's
replay in an original window (the card press seg3:4161, the town plan seg1:49D4 after a
takeover, the shop seg3:4266, the forced sale seg1:50D1, the timeouts of the offer and of
STAT, seg6:0FB4); those stay direct `Game` calls (`Authority::invoke`) as clock steps
until A3. `PlayView::handleKey` with its terminal keys (W, Enter ends the turn, digits,
I, N, B, T) serves only `--play`; the game window's main-window keys use
`GameWindow::mainWindowCommand` (arrows: Step, Space / Backspace: Risiko's CHANCE /
STOP), so the terminal keys no longer reach it. The behaviour is unchanged: the scripted
games of `tests/authority_test.cpp` compare state and viewer log with direct calls, and
smoke runs of `--game` and `--play` (computers only, one human with computers, two humans,
`--roll`, `--cards`, `--invest`, `--estates`) give the same log before and after.

Sender-side presentation values: `CancelRoll.a` (`reelsDrawn`: whether the lever's
animation had ended, which decides one draw of the generator, game.cpp `cancelRoll`)
and `PressReturn.a` (`aligned`: the drawn vehicle on the cell grid, seg2:2C0F) come
from the sender's presentation. Local commands keep them; for a network client the host
must derive both from its own clock (A3) and ignore the client's values.

Revisions for the network (draft, not implemented): local commands are created at the
current revision, so the check never fails. A remote driver holding an arrow sends steps
faster than acknowledgements return; requiring the exact revision would refuse every
step after the first. Options for A3 / B1: `expectedRevision` optional (0 = any) for
`Step` and the Risiko keys, whose legality the authority checks anyway; or a base
revision per phase (the revision at which the acting player's Move phase began) that
stays valid for all steps of that drive. The decision belongs to the protocol round.

### Stand A3a (2026-12-01): clock steps and session rules as host events

Stage A3 is split. A3a moves every clock step listed under "Stand A1" into the authority
without changing when it happens: `ClockKind` (`src/command.hpp`) names them, and
`Authority::clock` (`src/authority_clock.cpp`) makes the same `Game` call, counts a clock
event and raises the revision. The window and `PlayView` call it at exactly the points
where they called `Game` before (the slot window closed, the drawn vehicle on its last
field, the balloon landed, the stop's windows closed, the TimeOut second, the Risiko
wait of `RisikoTicker`, a computer stage per frame, the computers' presses in the card
window, town dialog, card shop and forced sale, the year balance's show and end). The
window's calls for a computer (the timeouts of the offer and STAT, seg6:0FB4, and the
rows a computer's replay presses) are `ClockKind::ComputerCall` events. Every duration
stays where docs/formats.md puts it (the views and `src/computer_replay.hpp`), and the
random order is unchanged: `tests/authority_test.cpp` runs the scripted games' clock
through the authority and compares with direct calls.

`SessionRules` (`src/authority.hpp`) records the rule inputs that are no commands: the
original canvas width (`setMapCanvas`, the area Tschüss / Flugzeug avoid, seg2:46C8),
[Setup] TimeOut, ComputerExtraCards, random events and [Setup] Colorcycle. The window
sets them through the authority (a changed value is a host event; Colorcycle always,
because seg5:186A runs again at OPTION's close). Locally they still follow the settings
live, as in rally.exe (TimeOut is read every frame); `resetControls` reads the record
back after a new game or a load. A network game fixes them at its start (lobby, stage
B); saving them is A4.

Still open, stage A3b: the host decides the timing itself. `advance(simMs)` on a host
clock produces the steps above from the durations in docs/formats.md (lever and reel
waits, seg6:0F60 passes, the computer's replay waits, the Risiko waits, the year
balance's timeline, STAT's and the offer's 2 × 2500 ms timeouts), and the window answers
with `PresentationDone{eventId}` acknowledgements; locally at once, in a network game
only from the affected or acting player, with a timeout (user decision 2026-12-01).
The host also derives `CancelRoll.reelsDrawn` and `PressReturn.aligned` for network
commands from its clock, takes a Risiko press at its arrival, and lets only the host
skip the year balance or a scene (since protocol 30 also the input owner, through the host). A3b changes who owns the timing, so it needs the
per-window timing evidence re-expressed in simulated time; until then the window's
presentation remains the clock.

### Stand A3b (2026-12-01): the host's clock, answers of remote views, revisions

`HostClock` (`src/host_clock.hpp`, no SDL) sits between the window and
`Authority::clock`. Decision: the host's own window stays the timing source. It runs the
same presentation as in hotseat play (everyone watches the active player's turn) and
already carries every traced duration (slot lever and reel passes, seg6:0F60 pauses, the
computer's replay waits of `src/computer_replay.hpp`, `Game::risikoTickMs`, the TimeOut
second, STAT's and the offer's 2 × 2500 ms timeouts, the year balance's timeline); a
second simulated clock re-expressing them would duplicate that evidence and could drift
from it. The window proposes each clock step where it called it before; `advance(ms)` /
`advanceTo` passes host time.

- Local policy (the game window and `--play`): every step is made at once, in the
  proposed order: the same calls as A3a (`tests/host_clock_test.cpp` compares a computer
  game with direct calls).
- Network policy: a step that ends with a remote human's view — `FinishSpin` (his slot
  window), `SettleLastField` (his vehicle on its last field), `FlightReturn` (the
  balloon), `AutoEndTurn` (the windows of his stop) — waits for `PresentationDone{id}`
  from that player's client only, or for the timeout (`kDefaultAckTimeoutMs` = 10 s, not
  an original value, to be confirmed with the user). Later steps queue behind it and are
  made in order; a step proposed again while queued is not queued twice. Since round
  mp-net-turn2 there is no timeout at all (user goal 2026-12-02: a hotseat screen waits for
  the player; a lost client's steps are released when a computer or the host takes his
  slot), and a step whose state the game has left is dropped unmade (see "alternating
  turns" below).
- Skipping: the skippable shows (`SkipShow`: stage announcement, finish, year balance,
  victory) run on the host's window; their steps wait for no client. The card films and the
  event scenes are not skippable in rally.exe (see "pixel parity" below) and are not among
  them. The host and the input owner skip the shows for all (user decision
  2026-12-09, replacing 2026-12-01's "only the host skips"): a client owner's key or click
  goes to the host as `InputKind::ShowSkip` (protocol 30, `src/show_skip.hpp`), and the
  host's window takes it while that show still runs; the other clients' input does nothing.
- Risiko: `RisikoPress` / `RisikoStop` (and `Step` for a held arrow) may carry
  `kAnyRevision`; the press counts when it arrives at the host, scored at the next tick
  as for a local key (`Game::risikoPress`, seg7:6C0D / 68C5).
- Sender-side values: for a remote client the authority replaces `CancelRoll.a` and
  `PressReturn.a` with the host's view (`Authority::setHostView`: the slot window's
  reels set turning by the lever's callback seg2:7671, `GameScreen::slotReelsDrawn`, and
  the vehicle on the cell grid, `!moving_`); without a view the command is refused
  (`NoHostView`). Local commands keep their own values. The slot window's own keys
  (lever, stop, release) of a remote player are presentation input that the protocol
  (stage B) forwards to the host's slot window.
- Revisions: a clock event raises the revision only when it changed the game. Decided on
  the Game's guards rather than a state hash (`SaveCodec::encode` leaves out mid-turn
  state such as a pending spin or the Balance phase, and costs a full encoding per
  frame) or the return value (`computerAdvance` returns false after drawing a computer's
  card choice): `computerAdvance` waiting for a window (`Game::computerAdvanceIdle`),
  `finishSpin` without a spin, `timeLimitSecond` without a running timer and `risikoTick`
  outside Risiko change nothing (only the viewer log may be cleared); every other step is
  proposed only when due and counts. A waiting computer stage per frame therefore no
  longer moves the revision.

### Stand A4 (2026-12-01): snapshot and log

`SnapshotCodec` (`src/snapshot.hpp`, no SDL) is the host's exact copy of a game in every
phase, separate from a save: the save's records with the generator restored (not the
loader's path, `Game::resumeLoaded`, which draws again like rally.exe) plus every field a
save leaves out — the Balance and Statement phases with the suspended player change and
the show's entries, a pending spin and its undo text, the obstacle question, a stop at a
barrier, the last field's decision and Flugzeug's Return, a computer's turn between
stages and its card, town, shop and sale plans, the TimeOut timer, the Risiko window's
flags, the stop's follow-ups, the flow switches, the session rules, the driver names and
the presentation counters. Left out: the presentation queues (notices, sounds, films,
music, the viewer log), which the host hands out as they are produced, and the barrier
links (built from the installation's map). Values are bounded when read; a refused
snapshot leaves the game unchanged. Saves are unchanged, so `kSaveFormat` and
`kRulesRevision` stay.

`Authority::snapshot` / `restore` add the session, revision, clock event count and slot
table; restoring starts with empty duplicate-id windows and log. With `setLogging(true)`
the authority keeps a log of what changed the game: accepted commands (as applied, a
remote sender's view values replaced), clock steps that changed it and session rule
changes, each with its revision; `Authority::replay` makes an entry's call.
`tests/snapshot_test.cpp` plays four games (a hotseat with a computer, a computer game;
slot window, Return arrival, STAT and year balance windows on; about 13,700 log entries;
phases Roll, Move, Arrived, Balance and Statement reached): a snapshot round trip after
every logged step, the log replayed from the first snapshot with the state hash
(FNV-1a of the snapshot) after every host step, 134 snapshots restored at sampled
revisions and played on to the same final hash, and every refused command (about 2,500,
including random kinds and arguments) leaving hash and revision unchanged. Multiplayer
saves (delivery step 4) can store this snapshot with the log; their file format is not
defined yet.

### Stand A5 (2026-12-01): what a viewer may know

`TableState` (`src/table_state.hpp`, no SDL) is what the views read of a game: the panel
(`playerInfo`, `formatNotice`), the card window and its play path, the card shop, the
town dialog's and statistics' rows, STAT, the year balance's board, the overview map and
the message window. They take a `const TableState&`; the host's `Game` is one (its
accessors, plus `cardTypeOfSlot` and `shopOffers` in place of the deck), so the local game
window passes its Game as before and nothing changes locally.

`PublicState` (`src/public_state.hpp`, no SDL) is the other: built by the host for a viewer
slot (-1 a spectator). It has no random generator, no deck order (the card shop's offer by
type, its `position` the index in the offer list, since the first deck position of a type
would tell the next card drawn; the Game answers the same way), no event countdown,
Dr. Drago's countdown reads 0, no computer plans, no other player's investments (rally.exe
does not show them); every hand with its card types (user decision 2026-12-02, replacing
the hidden hands of 2026-12-01: a network game shows what rally.exe's hotseat screen shows,
whose panel shows the hand of the player on turn; protocol version 9). The obstacle
question (seg2:24A6, text 600 with the card picture) is in the acting player's state only
(his answer), and `noticesFor` filters the messages per recipient the same way: the Yes /
No question for the acting player, every other message for all, card pictures included. The viewer log `Game::messages` (it names drawn cards) never leaves the host. `tests/public_state_test.cpp`
compares, during a played game and for every viewer, the views' results (STAT, the town
and statistics rows, the panel, the card window's choices) from a PublicState with those
from the Game, checks the hands and countdowns, and that another generator state
gives the same PublicState. The views that still read the Game directly (the game screen,
the window's dialogs) and the encoding of a PublicState for the wire belong to the remote
play and protocol rounds (B1, B4).

### Stand B1 (2026-12-01): session protocol and codec

`src/protocol.hpp` (no SDL, no I/O). A frame is a 4-byte little-endian length (1 ..
`kMaxFrameBytes` = 256 KiB) and the body: a message type byte and its payload, all
integers little-endian, numbers as IEEE doubles, texts with a 16-bit length. Messages:

| Type | Content |
| --- | --- |
| Hello | protocol version (`kProtocolVersion` 1), `kRulesRevision`, `kSaveFormat`, the SHA-256 of rally.exe of the edition, the board / town data fingerprint (`dataFingerprint`, the save's), the player's name (UTF-8, at most 64 bytes); `ProtocolCodec::mismatch` says what differs |
| Command | a `Command` |
| Ack | client, id and the `CommandResult` (accepted, reason, revision, rule result, duplicate) |
| Event | a log entry (command, clock step or rule change) with its revision and result |
| PresentationDone | the pending step's id and the answering client |
| PublicSnapshot | a revision and the recipient's `PublicState` |
| Notices | the recipient's messages (`noticesFor`), at most 256 |
| SnapshotRequest | the last revision the client has |

Decoding checks every field against its bounds (enums, slots, card types, amounts finite
and below 10^15, list lengths, UTF-8 without overlong forms or surrogates, an
accepted Ack without a reason, every `Rejection` up to `kRejectionCount`; in a PublicState
the indices views use directly against the receiver's board, towns and the 256 x 256 map:
player fields, origin, destination, the distance table's size, obstacle cells and fields,
message focus cells) and refuses missing or trailing bytes; `FrameReader`
splits a byte stream and ends it at a length of 0 or above the limit. No data of the
installation travels: a PublicState refers to the receiver's own towns (the data
fingerprint of Hello must match first). `tests/protocol_test.cpp` round-trips every
message through a byte-wise frame reader, every viewer's PublicState and filtered notices
of a played game (frames up to about 3 KB on the test board; the real map is about
25 KB), the Hello mismatches, and 40,000 fuzzed bodies (bit flips, cut, extended, random)
that must be refused or decode to bounded values; it also runs clean under ASan / UBSan.

### Stand B2 (2026-12-01): TCP transport

`NetTransport` (`src/net_transport.hpp`, no SDL, POSIX sockets, no new dependency): a
host listens (an address, or every address with IPv6 and IPv4 mapped; port 0 picks a
free one) and numbers its peers from 1; a client connects to one host (peer 0). Only
numeric IPv4 / IPv6 addresses are taken (no name lookup; discovery later). The default
port `kDefaultPort` = 41997 is a recomp value. One background thread per endpoint does all
socket work with `poll()` and a wake-up pipe; the frame loop queues whole frames with
`send` and takes events (`Connected`, `Message` with the frame body, `Disconnected`,
`Error` with a German reason) with `poll`, never waiting for the network. Stopping is
RAII: the destructor wakes and joins the thread and closes every socket. The transport
cuts the stream into frames (`FrameReader`) but neither decodes nor removes duplicates
(the authority does). A body of the single type byte 0 is the transport's keepalive,
sent after `keepaliveMs` (2 s) of quiet and never handed out; nothing received for
`idleTimeoutMs` (15 s), a frame length the protocol refuses, more than 4 MiB unsent or a
connect beyond `connectTimeoutMs` (5 s) ends the connection, and so do a frame begun but
not finished within `frameDeadlineMs` (10 s; a sender trickling bytes), no first message
within `firstMessageMs` (10 s, a host's peers: the Hello) and more than
`maxPendingFrames` (4096) or `maxPendingBytes` (4 MiB) received messages the frame loop has
not taken (a flooding peer cannot grow the host's memory); `send` refuses more than 4 MiB
queued for one peer. A host closes connections above `maxPeers` (16) or above
`maxPerAddress` (4) from one source address at once and pauses accepting for 100 ms when
out of descriptors (EMFILE / ENFILE); one pass reads at most 16 × 64 KiB per connection;
a failing `poll()` ends the thread with an Error event (peer -1). All these values are recomp choices, not original ones.
`tests/net_test.cpp` runs two endpoints in one process over loopback: 500 messages in
order, a 200 KB frame sent twice and handed on twice, a raw socket's frame byte by byte,
a bad length, a silent peer timed out while the keepalive holds a quiet one, aborts on
both sides and a local disconnect, the peer limit, a refused connect, names refused,
IPv6 loopback and the any-address host; it runs clean under TSan and ASan.

### Stand B3 (2026-12-01): lobby

The recomp menu has a page Netzwerkspiel / Network game (German or English after the
edition, like the Spielanleitung) with "Spiel eröffnen" and "Spiel beitreten". Both open the
lobby window (`src/lobby_view.hpp`, recomp, modal; the game behind it waits): paper and the
wooden window border of the installation's sprites, the game font, PLAYER's eight driver
rows and SBBUTTON's red focus frame. Its content and input are SDL-free
(`src/lobby_screen.hpp`), the network side too (`src/lobby.hpp`):

- Host: listens on every address at port 41997. A joiner's Hello is compared with the
  host's (`ProtocolCodec::mismatch`: protocol, rules, save format, edition, game data); a
  mismatch is refused with the reason (shown in the joiner's lobby) and the connection
  ends; a matching joiner waits for the host's confirmation (Return accepts, Backspace
  refuses). Driver rows cycle with Left / Right (or a click on a row's halves) through
  open, the host's player, a computer and each confirmed network player (one slot per
  player); Start needs two players, a human, and a slot for every confirmed player. A
  player who leaves frees his slot. Every change goes to the confirmed players as a
  Lobby message (protocol version 2 adds Lobby and JoinResult).
- Client: an address row (keyboard: digits, '.', ':', a-f, brackets; IPv4, IPv6,
  `address:port`, `[v6]:port`; the pad: Up / Down turn the last character through
  `0-9 . : a-f`, Right adds one, Backspace removes one, Return connects), then the host's
  lobby read-only with its own driver marked and the state (waiting, joined, refused with
  the reason, connection lost).
- Start: the host's game starts with the lobby's slots (`newGame` with P0..P7: open, human,
  computer) and hands the network players' slots to their clients in the authority
  (`assignRemote`); clients learn it from the Lobby message. Their windows and commands
  are stage B4.

`tests/lobby_test.cpp` runs a host and four joiners over loopback (another edition
refused with its reason, one refused by the host, two confirmed, slots assigned, moved
and cycled, a leaver's slot freed, the start) and the window's rows, address editing and
parsing. The page is covered in `tests/recomp_menu_test.cpp`.

**Network play in the original windows (2026-12-02, user decision; recomp additions).**
Network play no longer needs the recomp menu (its page stays as a second way):

- *New-game choice* (`src/new_game_choice.hpp`): "Neues Spiel" of the title's MAIN (WM_COMMAND
  1020; in rally.exe seg4:0DA9(0) → PLAYER) first opens a window drawn by MenuView exactly
  like MAIN (same frames MENUN / MENUG, font, keys, mouse, pad) with our own items, not
  items of the language file's menu resources: "Einzelspieler" / "Mehrspieler" (English
  "Single player" / "Multiplayer") and "Zurück" ("Back", back to the title like Escape; user
  decision 2026-12-02). Einzelspieler has the focus, so Return, Return keeps
  rally.exe's flow with one press more, and opens PLAYER unchanged. Mehrspieler shows
  "Spiel eröffnen" / "Spiel beitreten" / "Zurück" ("Host a game" / "Join a game" / "Back").
  Escape / Backspace: on the first level back to the title as cancelling PLAYER, on the
  second the first level ("Zurück" is on both levels the checked item MENU's Escape chooses,
  seg5:543D).
  The in-game "Neues Spiel" (1060, seg4:075B) leads to the title, so it reaches the choice
  through 1020 too. `--setup` and the Demo (1024) bypass the choice.
- *PLAYER as the host's lobby* (`src/player_lobby.hpp`, `src/game_window_setup.cpp`):
  "Spiel eröffnen" opens PLAYER with a LobbyHost on port 41997 (no lobby window) whose
  slots start from [Player] P0-P7. A driver button cycles off → human → computer → network
  player → off (rally.exe's cycle 0 → 1 → 2 → 0, seg1:0A79, is unchanged outside host
  mode). The network state takes the earliest confirmed joiner (join order) without a
  driver; without a free confirmed joiner the state is skipped. A network player's driver
  does not cycle (user decision 2026-12-02): the message window asks with Dr. Drago's
  portrait "Soll Mitspieler <Name> entfernt werden?" ("Remove player <name>?"); Ja removes
  him (`LobbyHost::removePeer`: he hears "Der Gastgeber hat dich entfernt." as a refused
  JoinResult, the connection ends, his driver is off), Nein changes nothing; the question
  is withdrawn when he leaves meanwhile. A
  network driver shows the human picture with our own small network symbol (three nodes,
  SDL primitives, no original art) and his name in the name field, read-only (no text, no
  on-screen keyboard). The strip between stop and star shows only static information:
  below the extra-cards switch the port line and the joiners without a driver.
  The star (a click, or Return / Space with the star focused, seg1:0FD7) starts like the lobby
  window's Start (`startNetworkGame`, with the Yes / No over a running game), the names
  from PLAYER's fields, the extra switch kept in [Extensions] and applied as TEMP's start
  does (there is no TEMP in a network start, as before). Return (user decision
  2026-12-02 for the network lobby, which round player-fkeys found to be rally.exe's
  rule everywhere in PLAYER): Return in a name field only ends the editing (SBINPUT moves
  the focus, seg1:2144, and posts Return on to PLAYER, which ignores it, seg1:0C74); on a
  button it acts as Space, i.e. as a click on the focused button (seg1:0FD7), so it
  starts only with the star focused; F1–F8 and F10 are the click on a driver and the star
  (docs/formats.md "Player setup"). Stop / Escape ends the host and
  returns to the title as PLAYER's cancel (a question first while connections exist); the
  host's slots are not written to [Player]. Outside host mode PLAYER is pixel-identical
  to before.
- *The lobby's dialogs* (user decision 2026-12-02): what needs the user's attention opens
  the game's message window INFO (seg6:51EA; procedure seg6:5492, paint seg6:59C6) as
  the quit question does (seg4:0EDF: buttons 4, MB_YESNO, the showmaster picture), with
  our own texts (`kRecompNoticeText`, not texts of the language file) and its keys, clicks,
  pad and sounds (left / right choose, Return / Space keep the choice, Escape / Backspace
  answer Nein, seg6:579F; a click on a button, seg6:54BB; Plopp02 on channel 0 when it
  closes, seg6:5627). Host: each waiting joiner is asked "<Name> möchte beitreten.
  Annehmen?" ("<Name> wants to join. Accept?"), Ja accepts, Nein refuses; an accepted
  joiner gets the first driver that is off (slots 0-7) as his network driver with his name
  and the marker (`player_lobby::seatAccepted`, user decision 2026-12-02), and only without
  one he waits for a driver button; several joiners
  one after another in join order (`player_lobby::LobbyDialogs`); a joiner who leaves
  while asked has his question withdrawn (`MessageView::withdraw`). A confirmed player who
  leaves and a join refused by the rules (another edition, a full game) are messages
  without buttons; Stop / Escape with connections asks "Netzwerkspiel schließen?", the
  star over a running game "Laufendes Spiel beenden ...?". Joiner:
  a refusal, a connection closed by the host or lost, a connection that fails and an
  address that is none are messages with the reason; the refusal shows Dr. Drago's
  portrait `bmp/<n>/qp.bmp` instead of the showmaster, as his own messages pass it to
  seg6:51EA (`%s\%d\qp.bmp`, DS:3DEE pushed at seg2:BAB5; user decision). While a message is open over PLAYER
  the pad's A is Return (not Space / the on-screen keyboard).
- *The join dialog* (`src/join_form.hpp` no SDL, `src/join_view.hpp`; user decision
  2026-12-02): "Spiel beitreten" opens a dialog in the scheme of the save dialog (seg8:B157,
  paint seg8:B6B4 / BA8A, keys seg8:B578; `src/save_view.hpp`): 558 pixels wide, the frames
  KO_Z / KO_ZI of `sbs/ls.sbs`, the header "Spiel beitreten" in Arial 22 weight 600, white,
  shadow 1, one strip per field (the focused one KO_ZI, white), the footer with the language
  file's texts 116 (Nein) and 114 (Ok), the chosen one white. Fields: Adresse (IPv4 /
  IPv6, `LobbyScreen::appendAddress`), Port (digits, 1-65535, default 41997) and Dein Name
  (SBINPUT's rules), their text in SBINPUT's Times italic with the caret. Keys as the save
  dialog: Up / Down move between the rows (the footer is a row of its own, the pad's way
  to it), Left / Right choose Nein / Ok, Return on a game or the footer acts with that
  choice while Return in a field goes on to the next row (Adresse → Port → Name → the
  footer; recomp choice of 2026-12-02, the save dialog has no fields), Escape and a right
  click close, a click chooses a row or the footer's regions (seg8:B974 / B9B4); in a field
  Backspace erases (SBINPUT, seg1:1FB3) instead of closing. The pad's A opens the
  on-screen keyboard on a field. Ok connects (`LobbyView::connect` without its window);
  a missing address, a port in the address field, a port outside 1-65535 and a failed
  connection are messages; Nein / Escape returns to the choice's second level. The last
  address, port and name come back.
- *PLAYER as the joiner's window* (client mode, the mirror of host mode): once connected,
  PLAYER shows the host's Lobby message (network drivers with the marker, the own one
  "(du)"), no star (the host starts; it is neither drawn nor focused), the strip only the
  state. A driver that is
  off or a computer's can be chosen (user decision 2026-12-02: a click, Space on the
  SBBUTTON focus or the pad's A): the client sends `SeatRequestMessage` (protocol version
  7) and the host's `LobbyHost::requestSeat` moves him there only when he is a confirmed
  joiner, the game has not started and the slot is off or a computer's; his earlier driver
  goes back to what it was before him (`LobbyHost::origin`: off or computer, also when he
  leaves). The host's humans and other network players' drivers answer with sound 7 like a
  disabled SBBUTTON (seg1:1357); the host's own buttons still decide
  (connecting, waiting for the host, joined); Stop / Escape ends the connection and returns
  to the choice's second level. A refusal or a lost connection is a message (see above)
  and the join dialog opens again. When the host starts, the client's game window starts as
  before (`startClientSession`). The lobby window remains for the recomp menu's network
  page and the host's pause question.

`tests/player_lobby_test.cpp` covers the choice's items, ids and ways back, the seating, the
driver cycle with one and two joiners, the questions in join order (a joiner leaving while
asked: withdrawn, no message), the host's messages (a player left, a refusal by the rules),
the joiner's refusal message once per connection, names, a leaver, the strip, the
joiner's view (joined, refused, not connected) and the address filter;
`tests/join_form_test.cpp` the join dialog's port validation, filters, rows, footer keys
and target. Smoke runs: two
game processes over loopback (host through the choice, a joiner typing the address with
`--press Text:…`), the joiner asked in the message window, accepted (Return) and seated,
the network game started on both; refused (Escape), the joiner's refusal message with
Dr. Drago; a click on the star and F10 while a joiner's question is open start nothing (the
message window is modal); the join dialog empty, filled and with a port error.

**LAN game browser (2026-12-02, user decision; recomp addition).** `src/lan_discovery.hpp`
(no SDL, POSIX UDP), separate from the TCP session protocol:

- *Discovery port* 41997/UDP (`kDiscoveryPort`, the number of the game port; not an
  original value). A joiner's join dialog opens a `LanBrowser` that sends a Query every
  2.5 s by IPv4 broadcast (255.255.255.255 and each up interface's broadcast address from
  `getifaddrs`) and to 127.0.0.1 (a host on the same machine). IPv6 (link-local multicast)
  is not done; the address field takes IPv6 addresses.
- *Answer*: every `LobbyHost` started from PLAYER or the lobby window binds the discovery
  port (`startDiscovery`, SO_REUSEADDR / SO_REUSEPORT; when it cannot, the lobby works on
  and the address is typed) and answers while its game has not started (the responder is
  closed at the start): the host's name (driver 1's), the program version (VERSION), the
  protocol, rules and save format, the edition's rally.exe hash, the game data fingerprint,
  the free (open) drivers and the TCP port. At most 32 answers a second (no amplifier).
- *Packets*: magic `DTVL`, format version 1, type (1 Query: a 32-bit nonce, 10 bytes;
  2 Answer: the nonce echoed, then the fixed fields, the name (at most 64 bytes UTF-8) and
  the version (at most 16 bytes); at most 256 bytes). Another length, magic, version or
  type, port 0, more than 8 free drivers, invalid UTF-8 and answers to another query
  (nonce) are ignored. Both sockets are non-blocking and polled from the frame loop, at
  most 64 datagrams per frame.
- *Rows*: up to four games as the dialog's first rows in the save slots' look (always four
  rows, the note and empty strips filling them, so the dialog keeps its height; control
  characters of a host's name are dropped, `lanPrintable`) ("Helmut Pohl
  – 3 Fahrer frei – 192.168.0.7", the port when it is not 41997), joinable ones first; a
  game of another edition, version or game data, or without a free driver, is shown in the
  grayed colour with the reason and takes no focus. While none is found the first row is a
  note ("Suche Spiele im Netzwerk ..." / "Kein Spiel im Netzwerk gefunden (UDP-Port
  41997)."). A game not heard of for 7 s drops out; the focus stays on a game across
  refreshes. Up / Down reach the games (pad: the d-pad), Return / A or a second click (a
  double click) on a game joins it with its address and port; the fields stay for a typed
  address.
- *Firewall*: the host must accept UDP 41997 (discovery) and TCP 41997 (the game); a
  router does not forward broadcasts, so games in other networks are joined by address.

`tests/lan_discovery_test.cpp`: round trip, every truncation, a byte more, wrong magic /
version / type, port 0, too many drivers, invalid UTF-8, oversized and foreign datagrams;
mismatch and labels; a loopback query and answer between a LanBrowser and a LobbyHost,
another edition's browser (not joinable), a started game dropping out, the rate limit.

### Reopening a saved network game (2026-12-02, user decision; recomp)

- *Save*: the host records the network players' slots and names with the game (save format
  10, `network` records, docs/save-format.md); a slot handed to a computer or to the host
  after a lost connection is no network player's any more.
- *Reopen*: a save with network players, loaded by Spiel laden or Spiel fortsetzen, asks
  "Als Netzwerkspiel eröffnen?" in the message window. Ja: PLAYER as the host's lobby for
  the loaded game (`LobbyHost::resume`): every slot as saved and fixed (human at the host,
  computer, off), the network players' slots waiting (`LobbySlotKind::Waiting`, protocol
  version 8, drawn with the network symbol and "wartet auf <Name>"). A joiner is asked as
  in a new lobby; on Ja he is placed on the waiting slot saved under his name, compared as
  rally.exe compares the name codes (seg10:22CA: A-Z folded, other bytes as they are;
  `LobbyHost::namesMatch`); without such a slot he waits for the host. The host's button on
  a waiting slot cycles through: a confirmed joiner without a driver, the host's own human,
  a computer, waiting again; on a seated network player it asks whether he is to be
  removed (his slot waits again). A joiner's own seat request only takes his saved slot.
  The star starts when no slot waits: the loaded game goes on (no new game, no start
  announcement, `startGame(false)` at host and clients, `LobbyMessage::resumed`) with
  the waiting slots as the host placed them (`Game::setComputer` for a computer); the
  clients get the state through the snapshot as always, the edition and data checks stay,
  and all network rules hold (no cheats, NetworkRule; the name codes are not applied again).
- *LAN*: such a lobby answers with `LanAnswer::resumed` (discovery format version 2) and
  its waiting drivers as the free ones: "Helmut Pohl – fortgesetztes Spiel, 1 Fahrer wartet".
- Tests: `tests/save_test.cpp` (round trip, format 9 without the records, refusals),
  `tests/player_lobby_test.cpp` (waiting slots, matching by name in lower case, cycling,
  removal, the start condition, a leaver), `tests/protocol_test.cpp` (Lobby with Waiting
  and resumed), `tests/lan_discovery_test.cpp` (resumed flag and label). Smoke: a saved
  network game loaded by the host, Ja, Bert rejoins by name, the game goes on at the saved
  state on both machines.

### Network game: synchronous presentations, view-only windows (2026-12-02; recomp)

Divergences found between host and client (two processes on loopback, `--net-port`,
scripted `--press`, the network player on driver 1 acting first) and their fixes:

- *A skip at the host did not reach the clients.* The host's Return skipped the stage
  announcement (ZIEL, seg7:4D0A / 4D35) and the game went on; the client kept showing it
  and later the next phase (ONFIELD, the slot machine) appeared behind it. Now every
  window counts the skippable presentations it starts in a network game (stage
  announcement, finish ZIEL, year balance BILANZ; `GameWindow::shows_`) and the host sends
  its counts and whether the last one runs (`ShowMessage`, protocol version 7) whenever
  they change, after the state of that update. A client ends its presentation the host has
  passed (skipped or ended) and does not start one the host is done with
  (`ShowState::passed`, `GameWindow::followHostShow`). Not skippable in rally.exe and
  therefore not sent: the card films (FLIC, keys dropped while it runs) and the event
  scenes (the message waits for the animation). The victory ends at the host with the
  title, which ends the network game for everyone.
- *The host answered a network player's windows by the computer's timeouts.* The
  investment offer (seg6:0FB4: 2500 ms, then VK_BACK) closed at the host after the
  computer's wait while the command was refused (NotOwner), and reopened, every 2.5 s;
  STAT (twice that time) closed at the host while the client still read it. For a network
  player's slot (`GameWindow::networkPlayer`) the host now shows these windows until the
  game moves on by the player's own command.
- *The host's local input and a network player's driver.* With scripted keys, clicks and
  the pad's keys during the network player's turn (Return, Space, arrows, Backspace,
  Escape, 1-4, map clicks, right clicks) no command reached the authority at the host:
  seg1:00D2's filter (src/input_filter.hpp) treats the network player like a computer,
  and the authority refuses the host's commands for his slot (NotOwner). The way the
  host could take his driver was Mitspieler (SwitchDriver twice: computer, then the
  host's human) and the takeover of computers; both are refused in a network game now
  (see "no cheats").
- *Leaving to the title kept the session,* so a game loaded or started afterwards was
  published to the clients; the title now ends the network game.

`tests/protocol_test.cpp` covers ShowMessage and SeatRequestMessage (round trip, bad
flags, negative counts, slot range) and `ShowState::passed`; `tests/net_session_test.cpp`
the delivery of the host's ShowState to a client and its skip.

### Network game: the input owner skips the shows (protocol 30, 2026-12-09; recomp)

User decision 2026-12-09: besides the host, the player whose input the window takes (the
input owner, `GameWindow::sharedOwner`, seg1:00D2's DS:94E2) skips the stage announcement,
the finish, the victory and the year balance, for every machine. In rally.exe's hotseat any
human may: ZIEL (finish and announcement), SIEG and BILANZ clear DS:94C4 in their WM_CREATE
(seg7:4DD7, seg7:805C, seg8:9A5E), so seg1:00D2 filters nothing while they run. Their keys:
ZIEL Escape, Space, Return (WM_KEYDOWN seg7:4D0A) and the left button (seg7:4D35), both clear
DS:A29C; SIEG the same while DS:9CDE is set (seg7:7DEA / 7E16, DestroyWindow); BILANZ Return /
Space (seg8:99BA -> 99CA) and the left button (seg8:99D3) set DS:8D5C, Escape (seg8:99AC) and
the right button (seg8:99DC) clear DS:A6F2.

- A client owner's key or click on the show in front (`GameWindow::showSkipInput`) goes to
  the host as `InputKind::ShowSkip`: the key or button, the show (`SkipShow`) and its count
  (`ShowState`'s serial; 0 for the victory). It is a press of his stream (the host holds his
  next input until its InputDone).
- The host checks the owner as for any input (`NetHostSession::takeInput`) and its window
  takes the key as his only while the same show with the same count still runs
  (`showSkipApplies`): a key that comes after the show's end would otherwise reach the
  window that came next. The host's ShowState then ends (or, for BILANZ's Return, advances)
  the show at every client, the owner's included.
- The host skips as before; a client that is not the owner sends nothing and its window
  does nothing (`if (netClient_) return;` in the show branches of `handleEvent`).
- `tests/show_skip_test.cpp` (codec, malformed forms, the host's rule) and
  `tests/net_session_test.cpp` (a press of his stream).

### Network game: desync check (protocol 31, round mp-net-desync, 2026-12-10; recomp)

User decision 2026-12-09 (modernisation after hotseat parity, point 1): host and clients
compare a checksum of the authoritative state the client mirrors, not of the picture, and a
client whose mirror differs takes a fresh one from the host without the player noticing. No
rule of rally.exe is involved (a single-machine game has nothing to compare).

- What is compared: the mirror (`SnapshotCodec::encodeFor`, "Stand B4b1"), the redacted
  snapshot the client's window reads, so the hidden parts (generator, deck, countdowns,
  computer plans, others' investments) are equal by construction. The digest is
  `mirrorDigest` (`src/mirror_check.hpp`, no SDL), the 64-bit FNV-1a steps of
  `SnapshotCodec::hash` over the text: the host hashes the mirror text it sends, the client
  `SnapshotCodec::hash` of its mirror (the snapshot again; the message and cue queues are
  not part of it). `tests/net_session_test.cpp` checks over complete loopback games that the
  two never differ without interference (decode and encode of a mirror are exact), and
  `tests/mirror_check_test.cpp` that the mirror made again from a mirror equals the host's.
- When: once per mirror, i.e. per host revision sent to that client (and per resync). The
  host keeps the digest of the last mirror per peer and sends it (`DigestMessage`) right after
  the tick of its next frame (`NetHostSession::beginFrame`), so the client's window has had a
  frame with that mirror. A digest whose revision is not the mirror's any more (a newer
  mirror came) is skipped, never compared against a different state.
- Resync: a difference sends `SnapshotRequestMessage` with `resync` set. The host then sends
  that client alone its PublicState and mirror again with the next update (no ShowState, no
  messages, no cues, nothing to the other clients); `applyMirror` keeps the client's queues,
  so no message, sound or show is repeated, and the window draws the corrected state as any
  mirror. The host's game is only read (its own window and hotseat games are unchanged).
- Bounds (`MirrorCheck`): one request until a mirror has come; after `kMaxResyncs` (3)
  differences without a match in between, one log line and no further request until a
  digest matches again, so a lasting difference never reloads for ever. The new frames are
  bounded like every other (two u64; the flag 0 / 1).
- Visible only in the log: the client writes `NET t=… desync: mirror differs …`,
  `… resync n/3 requested …`, `… mirror equal to the host's again …` and the give-up line to
  stderr; with `--net-trace` also `TRACE … digests checked= skipped= differed= resyncs=` (the
  first comparison, then every hundred), `desync=differed/resyncs` in the client's trace line
  and `resyncs=` in the host's. Nothing reaches the window.
- Checked in a two-process run with a scratch build whose client renamed a player in its
  mirror once (revision 12): detected at the next frame, resynced, equal again 81 ms later;
  the picture digests (`stampcmp_digest.py`) show no difference. With the change made to
  every mirror the client asked three times and then stopped.

### Network game: rejoining after a lost connection (protocol 32, round mp-net-rejoin, 2026-12-10; recomp)

User decision 2026-12-09 (modernisation point 2): a network player whose connection was lost
starts the program again, joins the running game (a LAN row or the address in the join dialog)
and gets his driver back in the middle of the game, with the whole current state, and the game
goes on. No rule of rally.exe is involved (one screen has nobody to rejoin). Delivery step 3
above ("reconnect using session identity, a reconnect credential and an authoritative
snapshot") is this.

- *Credential* (`src/rejoin.hpp`, no SDL): when the host starts the game (`LobbyHost::start`)
  each network player's driver gets a random 128-bit token, and the host session a random
  64-bit id, both from `std::random_device` (never from the game's generator, whose draws
  decide the game). The joiner takes one `CredentialMessage` (session, driver, token) per
  connection, only after the host accepted him and before the Lobby that starts his game (a
  rejoining connection takes none), and keeps it (`src/rejoin_store.hpp`): one file per host
  session in `$XDG_DATA_HOME/dtvr-recomp/network` (`session-<id>.txt`, mode 0600 set explicitly
  in a 0700 directory, written through a fresh temporary file (`O_EXCL | O_NOFOLLOW`, an orphan
  removed first) and renamed, at most 16 kept, the oldest pruned; the format is exact and
  bounded, numbers checked before they could overflow, links and other files skipped). A
  relative `XDG_DATA_HOME` is ignored; without an absolute one or `HOME` nothing is stored
  ("keine Rückkehr möglich", never the working directory).
- *Rejoining, challenge and proof*: the token never leaves the joiner's machine again. The Hello
  is the plain one of every join. A running game (`NetHostSession`,
  `src/net_session_rejoin.cpp`) takes a connection as a candidate (at most 8 at once, 10 s for
  Hello and proof), checks the Hello (edition / rules / data as in the lobby) and answers it,
  once per connection, with `RejoinChallengeMessage` (its session and a fresh random 256-bit
  nonce from `std::random_device`). The joiner (`LobbyClient`, given the stored credential by
  `GameWindow::joinGame`: for a LAN row the record of the session its answer names, for a typed
  address the newest record of that address and port) answers one challenge: when it names the
  session of his credential with `RejoinProofMessage` (his driver and HMAC-SHA256(token, nonce
  || session || driver), `rejoinProof`, `src/sha256.hpp` with RFC 4231 tests), otherwise with
  none. The host computes the same HMAC (`RejoinTable::prove`, compared in constant time, for a
  driver without a token as well) and the driver's state decides. A lobby sends no challenge,
  so a lobby host learns nothing of a credential. A proof of a lost driver takes it back: the
  authority's owner, the seat, the clock steps waiting for his view (`HostClock::retarget`,
  told to him again once his window runs) and the pause end when no driver is lost any more
  (the host's pause question closes; a client's pause window names the driver still missing).
  He gets JoinResult and a Lobby with `rejoined` (and `resumed`: no start announcement), his
  window starts as a client's (`startClientSession`) and asks for the state as at any start.
  Every other answer is refused with its reason (JoinResult with `refusal`, the connection
  closed 0.5 s later): none ("Das Spiel hat begonnen.", as before), a wrong proof ("kein Fahrer
  dieses Spiels gehört dir"), a driver still connected, a driver the host gave to a computer or
  drives himself. The last two follow the documented rule that such a driver "is no network
  player's any more" (section "Reopening a saved network game"); handing him back to a
  rejoining human is not decided (open question for the user).
- *Forgetting a credential*: only what comes from the game's own session counts, on the
  connection the credential was given on or a rejoin was proved on: the host's
  `SessionEndMessage` (protocol 32, sent when the host's user leaves the network game for the
  title or quits the program; the transport still sends what is queued when it stops, ends
  with FIN and reads until the other side closes, so no reset drops it; and frames read in
  one pass with the other side's end are now handed on before the Disconnected, which before
  dropped them), or the
  game over (`Phase::GameOver` in the mirror). A closed or silent connection alone keeps the
  record (the host idles a connection out after 15 s, a laptop asleep comes back to a game that
  waits for him), and nothing an unproved connection says (a challenge, a refusal) removes it.
  Otherwise a record goes when it is older than 7 days (`RejoinStore::kMaxAgeSeconds`, not read
  any more and removed at the next save) or the oldest beyond 16. A refused rejoin (a driver
  given to a computer or the host) keeps the record; each further try is refused with the reason.
- *Trust model*: the LAN game has no encryption and no host authentication. The proof keeps
  the token from anyone who only listens or only claims the session (its id is public in the
  LAN answer): a false host learns an answer to its own nonce, useless for any other
  connection. It removes no stored credential by merely answering or refusing; but a false host
  that speaks the protocol, is chosen by the player and accepts him into a game can end that
  "session" with SessionEnd and so delete his record (the LAN trust model: the player trusts
  the host he picks). Not covered: a machine in the middle that relays the real host's
  challenge in that very connection (it could take the driver, as it
  could read and change the whole unencrypted game anyway), and availability: anyone on the
  LAN can occupy the 8 candidate places or answer the discovery in the host's name and so
  delay a rejoin, and a lost record (another machine, a cleared data directory) cannot be
  recovered. The credential protects the driver from other players, not the network from an
  attacker.
- *The rejoined window*: once it asks for the state (its SnapshotRequest) the host sends it the
  messages its window still shows or has not taken (they went out while he was away) and to every
  client a `RejoinViewMessage` (protocol 32) with the host window's stop windows that open from
  the state at most once (town dialog, card shop) and whether its slot window runs, then the
  state and the mirror as always. Until then he gets nothing of the stream (the lobby would drop
  it). The rejoined window opens only those windows the host shows (a town dialog the host had
  closed in this stop stays closed, a spin whose window had closed is not shown again); the
  presentations follow the host's counts (`ShowState::follow`: a running announcement, finish,
  year balance or film is shown and follows the host's progress, a finished one is skipped).
  When the rejoined player is the one whose input is taken, every other window (the host's
  included) closes what his old machine's input had opened there (menus, the card window,
  Statistik, Übersicht, the stop's town dialog and card shop; their selections are in no state)
  and lets them open again from the state, as his new window opens them, sets an open
  investment offer's selection back to its start (Ja, 10,000; the new window opens the offer
  from its message again) and awaits no input of his old machine any more.
- *LAN*: a running game whose network players lost their connection answers the discovery
  again (format version 3: `LanAnswer::running` and its session) with those drivers as the free
  ones: "Helmut Pohl – laufendes Spiel, 1 Fahrer fehlt". Otherwise a started game is not found,
  as before.
- *Saved network games* still match their network players by name (section "Reopening a saved
  network game"); a save does not carry the credentials (open point: it would need the save
  format to hold private tokens and the mirror to drop them).
- Not rebuilt / known limits: a window that only shows a view (Umfeld's scrolling) keeps its
  state at the other machines; a client whose old
  connection is still half-open (no FIN, e.g. a cable pulled) is refused as "still connected"
  until the host's transport drops it (15 s without data).
- Tests: `tests/rejoin_test.cpp` (HMAC-SHA256 against RFC 4231, the proof, a false host with the
  game's session that gets no usable token, the credential once and only before the start (also
  with a stored key of an earlier game), SessionEnd heard before the close and a plain close
  that is no end, the records' age, the
  default directory, overflowing numbers, a planted temporary file; tokens, the table's verdicts, the store's format, bounds,
  permissions and pruning, the frames' round trips and refusals, the LAN answer, the clock's
  retarget, the credential at the start, and over loopback a lost client refused without, with a
  wrong or foreign token and another edition, then back with his token: the pause over, his
  commands taken, the mirror equal to the host's game; a second connection with the same token
  refused, a driver given to the host refused). The host's pause question takes its keys in
  every phase (`handleEvent`: before every game window); `--net-trace` writes each key it takes
  and each answer (`TRACE pause key=… focus=… result=…`, `TRACE pause answer=… done=…`, done=0
  for the computer inside the lost player's own move: "Jetzt nicht"). A scripted run must press
  them after the loss and before its own `--frames` end.

### Network game: the network player's own turn (2026-12-02, user play test; recomp)

Reproduced with two game processes on one machine (`--net-port`, the normal flow: choice →
Mehrspieler → Spiel eröffnen / Spiel beitreten, the joiner on driver 1 acting first):

- *The menu that opened by itself at the client* was ONFIELD. The client's Würfeln goes to
  the host (`LocalInput::setRemote`), so the window's call returns before the state
  changed; the mirror still showed the phase Roll without a spin, and `turnMenuDue`
  opened ONFIELD again in the next frame. Its Return chose Würfeln once more (refused,
  WrongPhase) and the menu kept the keys the client's slot window needed.
- *The slot machine at the host but not at the client*: the host runs a network player's
  slot window by itself as a spectator (then `GameScreen::setAutomaticSlots`; the host waits
  for the client's FinishSpin, `HostClock`), while the client's own interactive slot window
  lay under the reopened ONFIELD.
- Fix: `NetClientSession::awaitingHost()` — the client's last command has no answer yet or
  the state it produced has not reached the mirror. The client opens ONFIELD only after
  that, and drives a held arrow only one step per answered step (before, a step was sent
  every frame and refused at the host). The client's slot window now opens with the
  spin, the client stops the reels and drives; the host shows the same as a spectator
  (pictures in the private smoke runs).
- A client cannot skip the stage announcement, the finish or the year balance by itself
  any more: the host's window skips and its ShowState applies it to all; before, the
  client's own skip let it roll while the host still showed the announcement. Since
  protocol 30 (user decision 2026-12-09) a client whose player is the input owner sends
  his key or click on the show to the host (`InputKind::ShowSkip`, below).
- The host showed a network player's hand cards face up while the clients drew card backs;
  by the user's decision of 2026-12-02 every window now shows every hand as rally.exe's
  hotseat screen does (the redaction of hands is removed, `setHiddenHands` with it).
- *The invisible vehicle* (found by the tester): `GameScreen::loadDriverSprites` loaded the
  vehicle sets (<letter>.sbs) only for the slots in play when the screen was built and at
  `startGame`; a client starts its window before the host's first snapshot, so a slot that
  comes into play only by the snapshot (the client's own on driver 3 when its local
  title game had two players) never got its set, and the map skipped it silently. Now
  `GameScreen::ensureDriverSprites` loads a missing set from the draw path once (and
  reports a set that cannot be loaded); smoke: host with computers on drivers 1 and 2, the
  joiner on driver 3, his set is loaded after the snapshot.

- *Messages of other turns at the client* (tester): a message of the host's computer turn
  still shown when the mirror's current player had become the client's own waited for a
  key, because seg6:0FB4's rule asks the current player (DS:94E2). A message now carries its
  maker over the wire (`Notice::actor`, protocol version 9), and at a client the asked
  player is the maker (`client_view::askedPlayer`): such a message closes by itself like the
  host's; the client's own messages still wait for him. Local play is unchanged.
- *A computer's investment offer at the client* (tester): the offer text (5321 / 5401 +
  random(2), seg8:6FBF) opened the offer window at every client, once late over the
  client's own slot machine. Who answers a computer's offer: as in rally.exe, nobody at the
  keyboard — seg1:00D2 drops a human's keys and clicks while a computer is the current
  player, and seg6:0FB4 posts 0x7EF after 2500 ms (VK_BACK, seg8:73B9 -> 714C declines);
  the host's window does exactly that. A client now opens the offer window only for an
  offer made for its own player (`client_view::offerShown`), never another's, so no stale
  offer reaches its own turn.

`tests/net_session_test.cpp` checks `awaitingHost` before the answer and after the mirror;
`tests/protocol_test.cpp` the actor on the wire (`client_view` was removed again in round mp-net-hotseat: the network game is the hotseat screen).

### Network game: alternating turns and the same spin everywhere (2026-12-02; recomp)

User play test of 7798eac: after a full turn of the network player nothing could be
clicked any more, and the slot machine's spin was seen only at the roller's window.
Reproduced with two processes alternating host and network player over several full turns
(`--net-trace` prints a line per change of the network state on each side; `--press`
gains `Drive` / `DriveStop`, an arrow the vehicle can take without turning back, and
`Shot`, a numbered screenshot):

- *The turn of a network player never ended.* `AutoEndTurn` (seg2:1618: after the stop's
  windows nextPlayer follows at once) was proposed only by the window whose player's stop
  it is (`!elsewhere(p)`, since B4b2). At the host a network player's slot is elsewhere, so
  the host never proposed it; the client's window proposes it only to answer the host's
  Pending, which never came. The game stayed in Arrived for good (trace: host `phase=2
  cur=1 pending=` empty from the arrival on, client `phase=2` with every key refused).
  Now the host also proposes it for a network player's stop (`networkPlayer(p)`), and it
  waits for his window's answer, given after his own stop windows (message, town dialog,
  card window) have closed.
- *The host's wait for an obsolete step.* The network player held an arrow onto his last
  field; his window sent `Step` (seg2:1CB0: the pass that aligns on the last field takes the
  held key; seg2:3620 is the MoveCounter — the reverse table DS:19E4, DS:9D40 decremented,
  DS:9488 = 1 — for a reversing key), which the host took, while the host's `SettleLastField` for the same
  field waited for an answer that never came (the client's mirror no longer had a last
  field pending): 10 s of nothing, every later step queued behind it. A queued step whose
  state the game has left (`HostClock::applies`: the spin taken back or finished, the last
  field settled, the balloon landed, the turn ended) is now dropped unmade.
- *No timeout.* The host ended a network player's spin or stop 10 s after its own view
  (`kDefaultAckTimeoutMs`, not an original value) while he was still choosing. By the user's
  goal of 2026-12-02 (multiplayer exactly as hotseat, no improvisations) the timeout is
  removed: every step waits for its client's answer. When his client is lost the game waits
  anyway; a computer taking over or the host's user driving on releases his steps
  (`HostClock::release`).
- *The spin at the other windows.* The other windows ran a remote human's slot machine by
  itself like a computer's (seg2:65B2 / 664E: the lever at once, out after 30 passes): it
  turned and stopped long before the roller pulled his lever, then waited closed. Now the
  roller's window reports its events (`SlotShow`: the lever, the pass of his stop key, the
  slide-out, a cancel; protocol version 10) — a client to the host (`SlotShowMessage`,
  before its CancelRoll, so the host's view of the reels has it), the host to every client
  with its presentations (`ShowState::slot`, the host's own spin or the one it follows).
  The other windows follow them (`SlotTiming::Mode::Follow`, src/slot_timing.hpp): the same
  lever, the same stop pass and thus the same frames, a late message caught up by its pass,
  sound 2 at his lever and stop key, the window closed at once for a cancelled roll, slid
  out after the count when the game has finished the spin without the slide-out. The host
  driving on for a lost player takes the window's keys (`SlotTiming::takeOver`). A
  computer's spin still runs by itself everywhere.

Single player and hotseat are unchanged: a local window is never a follower, the
`AutoEndTurn` condition is the old one without a network game, and the local clock policy
makes every step at once. `tests/slot_timing_test.cpp` (keys, automatic, follower: same
frames, catch-up, cancel, end), `tests/host_clock_test.cpp` (no timeout,
release, obsolete steps dropped),
`tests/protocol_test.cpp` (SlotShow in Show and SlotShowMessage, bad values).

### Network game equal to hotseat: audit (user goal 2026-12-02)

User goal of 2026-12-02: "Baue einen Multiplayer-Modus, der ingame dem eines
Hot-Seat-Spieles entspricht, keinerlei Improvisationen." Every window shows at every
moment what rally.exe's hotseat screen shows; the only difference is whose input a machine
takes (the owner's of the slot rally.exe asks; for everything else seg1:00D2's drop). A
three-round run (host human, network human, a computer; `--shot-every 1000` on both
sides, pictures of one second paired) after round mp-net-turn2: the turns go round
(months 1 to 4, nothing dead), the spin is the same, but 190 of 317 paired seconds differ
in the game area. The network code's deviations from hotseat, and what becomes of them:

| Deviation (where) | Evidence / decision | Verdict |
|---|---|---|
| seg1:00D2 drops another machine's keys (`elsewhere`, `computerTurnFilter`) | the goal's input rule | kept |
| A network human's stop windows (town dialog, card shop, forced sale, discard card window, ONFIELD) were not opened at the other machines (`elsewhere` in game_window_frame.cpp / dialogs) | none: hotseat shows them | removed (protocol 11): they open for every human (`!isComputer`), their keys are the owner's, replayed |
| A network human's messages closed by themselves after 2500 ms at the other machines (seg6:0FB4's computer rule applied to `elsewhere`) — seen in the run: the snow message closed at the host, open at the client | seg6:0FB4 asks for a computer (seg2:5C02) only | removed: the timeout asks `isComputer`; the owner's key closes them everywhere |
| `client_view::askedPlayer` (a message of another turn closes by itself at a client) | none (recomp) | removed (src/client_view.hpp deleted) |
| `client_view::offerShown` (a client opens only its own investment offer) | none (recomp) | removed: shown everywhere; a computer's declines by seg6:0FB4 on every machine |
| STAT / offer of a network player closed when the game moved on (`networkPlayer`) | none | removed: closed by his replayed key, as a human's in hotseat |
| The zoom, scroll, Umfeld and overview of the player on turn were this machine's own (seen in the run: host zoomed, client not) | none: hotseat has one view | removed for what keys and buttons do (menu Zoom, Umfeld, Übersicht, the keys); the map's edge scrolling by the mouse's position is not shared (mouse movement is not sent) |
| The main menu MAIN1 (Hauptmenü) and what it opens (save dialog, options, quit question) | hotseat: one screen; here a machine's own session (saving, a new game and the end leave the network game, B4b) | user decision 2026-12-09 (protocol 28, round mp-net-parity12): shown on every machine with the owner's content, only his input acts; no save, setting or leaving at the others (`src/owner_windows.hpp`). Replaces protocol 25's hold of the turn menu |
| `ShowState` skip-follow (stage announcement, finish, year balance, victory) | hotseat: these windows clear DS:94C4 (seg7:4DD7, 805C, seg8:9A5E), so seg1:00D2 lets every human's key reach them | user decision 2026-12-09 (protocol 30, `src/show_skip.hpp`): the host and the input owner skip, for all (the host's window takes the owner's `ShowSkip` while that show runs, ShowState ends it at the clients); the other clients' keys do nothing. Replaces 2026-12-01's "only the host skips" |
| `awaitingHost` (no ONFIELD / held-arrow step on a mirror older than the own command's answer) | technical: the hotseat window acts on the state its command produced | kept |
| HostClock's 10 s timeout | none | removed (round mp-net-turn2) |
| A remote human's slot machine run by itself | none | removed (round mp-net-turn2: `SlotTiming::Mode::Follow`) |
| No AutoEndTurn for a network player at the host | none (a bug) | removed (round mp-net-turn2) |

Implemented (round mp-net-hotseat, protocol 11, `src/game_window_share.cpp`): every window
runs the same windows from the same authoritative events — the host's game state and the
input owner's window input. The input owner is the player seg1:00D2 asks
(`GameWindow::inputOwner`: a shown message's candidate, else DS:94E2; STAT's player); a
machine whose own human that is sends each key, button and wheel step (`InputMessage`)
before its window handles it and `InputDone` after; the host relays both, the network
player's in the order of his stream (before the commands his input produced) and InputDone
with its revision after them. Every other window replays the input as the owner's
(`GameWindow::replayInput`: `elsewhere` is false for the owner's slot meanwhile, so
seg1:00D2's filter and the input guards let it through) — menus, town dialog, card shop,
card window, messages, Risiko, STAT, the offer and the view keys move as at the owner's
machine. Its commands are not sent: a client sends only its own slot's, the host's
`LocalInput` takes a network player's slot's commands from his machine alone
(`LocalInput::act`), and the card window's immediate opening (seg2:0B08) is predicted the
same everywhere. Until the replayed input's commands are in its game a window opens nothing
by itself (`awaitingOwner`, like `awaitingHost` for a client's own commands). A point is sent
relative to the window it hit and placed through the receiving machine's own layout (protocol
13, below), so the machines need not share a resolution.
The one screen's view and clock: the host's `ShowState` carries its map origin and the
current player's zoom (a client's window takes them, `GameScreen::followView`) and its
window clock, on which a client's water cycle runs (seg5:3BB9, 50 ms; without it the
pictures differed in the water's phase only).

The presentation point: the per-second comparison showed a client's presentation a little
behind the host's, so a replayed key met another state (the owner's Return before a view
point, replayed when the client's vehicle stood on it, opened the sight there only). Each
input now carries the owner window's point — the revision it showed, the field its current
vehicle was drawn on and whether it moved, the message in front (`InputMessage`,
`inputPointReached`) — and a client replays it only once its own presentation has reached
that point; meanwhile the host's later messages wait in order (`NetClientSession::release`).
The host's window leads and replays at once. A client whose window stands without having
reached the point catches up with the host's state (its vehicles put where the game has
them, the messages the owner had already closed taken away; reported on stderr) and then
replays it; an input is never replayed on another state (a point still not reached is
reported as an error and the stream stays held).

The drive of a remote step (round mp-net-vehicle-drive, tester finding F1 of
mp-net-hotseat3): rally.exe takes a step only once the drawn vehicle has reached its field
(the drive seg2:1C37 ends on the field at seg2:20CF before the next key starts a step), so its
window never sees the field change while the vehicle drives. The host applies a network
player's `Step` when it comes, which can be before its own drawn vehicle has arrived (its
frame takes the session's commands before the drive, `GameWindow::updateNet`); the vehicle was
then placed on the new field. In a network game such a step now waits in the vehicle's legs
(`src/vehicle_legs.hpp`, `GameScreen::driveVehicle` in `src/game_screen_drive.cpp`): the vehicle
finishes the leg it drives, arrives there as usual and then starts the step, so every window
drives every field. Presentation only; locally a step never waits (it is taken on arrival).

A computer's window operations (its town plan seg1:49D4, the shop seg3:4266, the forced sale
seg1:50D1, the card press seg3:4161 with the target choice, the closing of its ONFIELD) are
made by the host's window on its clock; it counts them (`ShowState::computerOps`, traced as
`cops=` by `--net-trace`) and sends each as it makes it (protocol 14, below).

Decisions that depend on the owner's presentation timing (round mp-net-hotseat; this
replaces A3b's "sender-side values": the host's view no longer judges a network player's
commands). They are made by the input owner's window and reach the others as events or as
his command's value; for the host's own players the host is the owner, so local play is
unchanged:

| Rule (rally.exe) | Depends on | Made by / transport |
|---|---|---|
| Lever, stop key pass, slide-out of the slot window (seg2:6A09, 6AA2, 6B08) | when his key came in the reels' passes | owner: `SlotShow` (protocol 10) |
| CancelRoll's one reel draw (seg2:69AD -> 776A, reels set turning by seg2:7671) | whether his reels already turned | owner: `CancelRoll.a` kept by the authority (protocol 15: a client's mirror tells it that the roll can be taken back) |
| Return's arrival (seg2:0BC3 -> 0D38: the vehicle stopped on the cell grid, seg2:2C0F) | where his drawn vehicle stood | owner: `PressReturn.a` kept by the authority |
| Drive-on from a view point (seg2:1DE2 / 1E35 with the held key DS:A77A) | whether his key was held when his vehicle waited there | owner: `ViewPassMessage` (protocol 11, its time protocol 23); a followed vehicle waits there until it comes, then drives the passes it missed |
| The last field's pass or stop (seg2:1CB0 -> 3620 MoveCounter / 207C) | his held key when his vehicle aligns | owner: his `Step`, else his answer to `SettleLastField` (HostClock waits for him) |
| The held arrow's drive (seg4:01F2) | his key's hold | owner: his `Step` commands |
| Risiko's CHANCE / STOP (seg7:6C0D, scored at the tick seg7:68C5) | when his key came in the light loop | owner (user decision 2026-12-02, replacing the host-arrival rule of 2026-12-01): each `RisikoTick` waits for his window, which sends his presses before it answers the tick they belong to |
| A computer's message closing after 2500 ms (seg6:0FB4) | the window's clock | host: it sends the messages it closed so (`ShowState::computerClosed`, protocol 21; a count before), a client closes the same message when the host has |

The water cycle runs on the host's clock taken when its message arrives
(`NetClientSession::hostClockOffset`), not when a held stream lets it through.

A computer's window steps as host events (protocol 14, round mp-net-computer-catchup; user
decision 2026-12-04, replacing a client's own replays held to the host's count). The client's
mirror carries none of the computers' plans (`SnapshotCodec::encodeFor`: `aiCard_`, `aiTown_`,
`aiShop_`, `aiSale_` cleared), so a client's own replay never ran: it showed no computer town
dialog, card shop, forced sale or card press at all (run K5: the host's town dialog open with
four steps, the client's `pend=0` throughout). Now the host's window sends each step it makes
(`ComputerStepMessage`, `GameWindow::shareComputerStep`; after the state the step left,
`NetHostSession::shareComputerStep`): the opening of the card window, town dialog, card shop
and forced sale (with the town, the card window's mask, the player), the ONFIELD close, the
card focus and Space (with SELPLAYER's candidates and target, the discard's drop), the target
choice's close and every key of the town, shop and sale replays (the TownReplayOp /
CardShopOp / ForcedSaleOp kinds), each with the host's result (purchase or sale made: Plopp02
or Zaehler2) and the window's count after it (`afterAction`, `afterForcedSale`, the shop's
`afterSale` with its empty hand, the lock lifted). A client opens these windows and makes each
step when it comes (`GameWindow::applyComputerStep`, src/game_window_computer_net.cpp); its own
frame logic neither opens nor closes a computer's town dialog, forced sale or card shop. A
window's opening waits (the stream held, `NetClientSession::release`) until this window's
vehicle has arrived, the balloon landed and the finish played. Nothing reaches a client before
the host's screen shows it, and its game state is untouched (the mirror). Decoding is bounded
(window, op per window, value and count -1..65535, flags); a client never sends the message.

The host opens a computer's ONFIELD before the computer's first step also when the turn passed
to it in the frame's session part (a network player's AutoEndTurn answered in `updateNet`):
seg2:0864 calls seg2:068F, which creates the menu DS:1A1B "ONFIELD" (seg2:06C9 -> seg5:5214)
before seg2:0869 goes on with the computer (seg2:5C5A). Before, the host's computer stepped in
that frame and its ONFIELD never opened while the client's did (run K3).

User decisions of 2026-12-02 on the remaining points:
- MAIN1 in a network game: "Spiel speichern" only at the host (the host's game is the one
  saved; a client saves nothing, B4b) and "Neues Spiel" only at the host (it ends the network
  game for all): both grayed in a client's MAIN1 (`GameWindow::openMenu`). The options
  (sound, display, the recomp menu) stay each machine's own (they change no rule). "Rallye
  beenden" leaves the network game for that machine: a client quits (the host's pause
  question follows); the host's ends it for all after the quit question.
- The mouse: the input owner's mouse movement is shared (`InputKind::Motion`), so what
  reacts to its position (the menus' focus, the steering cross MCTRL) behaves the same; the
  cursor itself stays local.
- Screen sizes do not matter: Tschüss and Flugzeug avoid the map window of one canvas,
  1024, in every network game (`Game::setMapCanvas`, seg2:46C8; the largest original window
  and the rebuild's default), set before the game's rules are fixed; each machine still
  displays its own size, widescreen and scaling. Clicks and the owner's mouse movement are
  sent relative to the window they hit (protocol 13, `src/input_anchor.{hpp,cpp}`,
  `GameWindow::inputWindow` / `anchorFrame` in `src/game_window_share.cpp`) and placed
  through the receiving machine's own layout:
  - the sender names the window that takes the mouse now, in the order of the game window's
    input (STAT, film / sight, the steering cross MCTRL, the balloon, the message window, the
    menu, PICT / the slot machine, the overview or its cross, Umfeld, Risiko, the offer,
    Nägel, the flight, SELPLAYER, the card window, the card shop, the town dialog; else none);
  - without a window a click in the map window's client is a world pixel, placed by the
    receiver's own view origin and zoom (the host's, `followView`): the same cell, kept in the
    receiver's map client (a world pixel beyond a smaller view goes to its nearest edge, so the
    steering cross MCTRL still opens there, seg6:1798 -> seg4:0F52, and steers relative to its
    own box, seg4:103B); beside the
    map window (the panel) it keeps its distance to the canvas' right edge; elsewhere it is
    scaled with the canvas;
  - in a window with hit-test rectangles (the card buttons of seg3:0887, SELPLAYER's drivers
    of seg2:53BD) a point on one is sent relative to it and scaled to the receiver's
    rectangle of the same index: the same button, whatever its size at that resolution; a
    point there that hit no rectangle (a gap between card buttons) hits none at the receiver
    either (moved just beside the rectangle it would fall into);
  - Umfeld keeps the distance to the nearer edge of the view (its 0x3C strips, seg6:1798,
    bounds inclusive); a point between the strips stays between them on a narrower view;
  - every other point is relative to the window's rectangle and scaled to the receiver's
    rectangle of that window. Most of rally.exe's dialogs have one size at every resolution
    (CreateWindow immediates: MENU 0xC0 wide seg5:5254, ESTATES 0x22E x 0x1A4 seg1:4CB6,
    the card shop seg3:456B, STAT seg1:975B, Risiko seg7:67F7, the offer seg8:7027, Nägel
    seg3:1D27, the flight 0x100 x 0x114 pushed at seg3:3212 / 3215 for seg3:3226), centred
    by seg6:0000: there the point is the same pixel of the window, so the
    same row, tab or button; the windows sized by the resolution (the message window, the
    overview) are scaled.
  Keys and wheel steps carry no point. The wire bounds the window (< 16), the button index
  (< 32) and the reference size (1..8192 for a window-relative point; tests/protocol_test.cpp).
Tests: `tests/protocol_test.cpp` (Input / InputDone round trip, bad kind and slot),
`tests/net_session_test.cpp` (a client's input reaches the host in order, a forged slot is
refused, InputDone carries the host's revision, the host's input reaches the client).

### Measuring a network game (developer aid, round test-speed-1; recomp)

`--shot-every MS` (with `--shot-delay` at a client) saves the first frame of every wall-clock
period as `name-N.bmp` with a stamp `name-N.txt` (`GameWindow::shootEvery`,
`GameScreen::presentationStamp`). The stamp also holds 64-bit digests of the picture
(`src/shot_digest.hpp`, no SDL): FNV-1a over each pixel's RGB value of the very surface the BMP
is saved from, for the whole picture (`shot`), the map window (`shotmap`), the column right of
it (`shotpanel`) and the rest (`shotother`). Equal pictures give equal digests on every
platform, so host and client pictures pair up by their stamps alone; `--shot-bmp never` then
saves no BMP (a 65 s two-process run: 1.9 GB of BMPs become 8.6 MB of stamps). The digests see
every pixel difference; the private analysis scripts' BMP comparison ignores differences of up
to 16 levels. `--shot-only FILE` saves only the listed numbers as BMP, but a second run does not
reproduce a first run's pictures: the numbers are wall-clock periods and the two processes'
timing (connection, frame overruns, the network) differs from run to run, so the same number
shows another moment. A difference is caught as a picture only in the run that shows it.

### A vanishing standing vehicle (round mp-net-vehicle-sprite, 2026-12-09; recomp)

Tester report pixel-parity-7 F1: in long network runs one machine's map lost a standing
vehicle in one of its four frames for good (full3: slot 0 on field 239, frame `DL2`), the other
machine drew it. rally.exe enters every vehicle in play into the sprite list on every pass
(seg2:16C1 -> seg2:3D9C at 1904, from seg2:4F7D), so the missing vehicle is a rebuild fault. The
stamps of both machines held the same animation, position and sprite name, and a read-back
around the copy showed that `SDL_RenderCopy` of that texture changed no pixel any more. Cause:
SDL 3.4's software renderer (under sdl2-compat 2.32; the dummy video driver's renderer and the
fallback without a GPU) marks static textures for RLE; once such a blended texture has been
copied scaled while the clip rectangle cuts the scaled picture (the zoomed map at its edge),
every later copy of it draws nothing. The tester confirmed it independently: plain ARGB textures
with per-pixel alpha are affected as well as colour-keyed ones, and every scaled copy the clip
cuts triggers it. Which machine hit it depended on which frames its zoom
and scrolling drew, not on the game. All pictures now become streaming textures
(`src/texture_upload.hpp`, `createTexture`), which never take that path;
`tests/texture_upload_test.cpp` reproduces the SDL behaviour and checks the pixels against
`SDL_CreateTextureFromSurface`. Text textures live for one copy and keep
`SDL_CreateTextureFromSurface`. Hotseat was affected the same way; no rule, timing or protocol
changed.

### Network game: pixel parity (round mp-net-parity, 2026-12-04; protocol 15)

The tester's paired screenshots of host and client (base f99a155) found four content
differences; their fixes:

- *The client's first stage announcement showed another destination.* Its window started
  the start's announcement (seg4:0E92 -> seg7:372F(2)) in `startGame(true)` right after asking
  for the snapshot, on its own default game (destination 259 instead of the host's 426). A
  client now waits (`GameWindow::firstAnnounceDue_`) until the host's mirror has been applied
  (`NetClientSession::mirrored`) and the host's ShowState is there, then starts it if the host's
  window runs it, or counts it as skipped if the host has passed it. Every later announcement
  starts at a client only while the host's window runs that one (`announceSeedReady`: the
  host's count one ahead, active), never before it.
- *The announcement light jumped differently.* rally.exe draws the jumps from the game's rand
  (seg7:3D6D-3D75 -> seg5:1E2C); the rebuild gives the light a presentation generator (their
  number depends on the voice's playback and keys, docs/formats.md "Stage announcement
  light"), seeded by the window's clock. The host sends the seed its window used
  (`ShowState::announceSeed`, `StageView::lightSeed`) and a client's light uses it
  (`StageView::LightRule::seed`), so the jumps go over the same towns; the game's generator is
  untouched (no draw, nothing of it sent). Locally the seed stays the window's clock. How
  many jumps a window makes depends on when its loop leaves Part02 (seg7:3F28), which
  rally.exe takes from its voice device; with the clients' own devices that was not a jump
  more but the whole light: the tester's two-process run (dummy audio) saw the client still in
  Part01 at pass 350 when the host had named the town at pass 331, and the host's end closed
  the client's window before its light or town voice (see the next round).
- *Messages lost their picture at the client.* `Game::pushNotice` hands the notice to the
  network tap when it is made; the investment result (prof.bmp / fuss.bmp, seg8:65C0 / 6428),
  Dr. Drago's action messages (qp.bmp, seg2:BAB5 ...), his sit-out texts 3251-3255 (seg2:C040)
  and the Weihnachten gift's card (seg3:126F) set the picture afterwards on the queued copy.
  They now build the notice with its picture before it is published (no caller changes a
  notice after `pushNotice` any more; the gift's card is taken from the deck before the
  message, which draws nothing). Tests: `tests/drago_laugh_test.cpp` (every tapped notice
  equals the queued one), `tests/public_state_test.cpp` (the investment result's picture).
- *A network player could not take back his roll; the host's window closed his slot window
  alone.* seg2:69AD asks DS:A780 <= 2, DS:9AD8 != 0 and seg2:5C02 (a human) on the screen
  where the key comes in. The mirror had no undo at all, so `rollCancellable` was false at
  every client while the host's replay of the owner's key closed the host's window. The mirror
  now carries the fact that the roll can be taken back (`Game::kMirroredRollUndo`, never
  restored: `cancelRoll` refuses it; not the save before the roll, which holds the generator).
  The owner's window decides by its own slot window as in hotseat and sends `CancelRoll` with
  its reel value; the host takes the roll back; the host's and the other clients' windows close
  their follower windows on the replayed key on the same condition, and every machine shows the
  state the host made. Test: `tests/protocol_test.cpp` (the mirror's flag, no save text in it).
- *Ambient map animations a pass out of phase after a zoom.* A client noticed the zoom a host
  frame later and started the view's list (srand of the view, seg8:7F7D's list) from its own
  pass. The host now sends its list's tile origin and the host clock of the pass it started
  from (`ShowState::ambientX` / `ambientY` / `ambientSince`, `GameScreen::ambientOrigin`); a
  client whose list of the same origin started from another pass starts it again from the
  host's pass and runs the passes up to its own (at most 250, without their sounds). Exact
  only for windows of the same view size (the list depends on it, as before).

Rand of a network game and of hotseat (the tester's note): a network game and a `--no-title`
hotseat game with the same `--seed` differ from turn 1 because they are not started the same
way. `--no-title` plays the start-up game built from the seed (shuffle, destination); a game
started through the title (hotseat: TEMP; network: the host's lobby) is a new game drawn by
`PlayView::newGame` from the session generator, with the same draws in both (the set-up
windows draw nothing; the name codes of a network game are skipped, they draw nothing
either). The deviation found: the start-up game's own shuffle and destination advanced the
session generator before the title, which rally.exe never does (seg5:0029 -> seg1:028A
srand(time); the shuffle seg3:01AD is called only from the new game, seg4:0E67; the
destination seg5:1E2C only from seg7:3755 / 3D75; seg5:01B7 -> seg3:0000 builds the deck
without rand). A start through the title now takes the session generator back to its seed
(`PlayView::restartSessionRandom`, `GameWindow::start`); `--no-title` is unchanged. The
tester's static call graph of the start-up seg5:0029..020C found one function reaching rand
before a new game without the message pump: the intro seg7:0000, whose seg8:0E20 call at
seg7:1BC6 with mode 4 (table entry seg8:1345) is the pixel dissolve; the rebuild's intro draws
it from the session generator after the reset (`intro_view.cpp`, `IntroScript` wipe mode 4),
as rally.exe after srand. The pump's idle path seg2:1C37 draws rand (the ambient list,
seg8:83A0) only behind DS:94C4 and DS:94E6 (seg2:1C4B / 1C54); DS:94C4 is 0 in the data image
and set only by game windows, a new game or a load. Window procedures run by messages
(WM_TIMER and the like) are outside a static graph; the title's reach rand only through the
new game (seg4:0DA9) and the dice key (seg2:0BC3).

### Network game: the announcement follows the host's loop (round mp-net-announce-follow, protocol 16)

rally.exe's announcement loop leaves a state when its voice device reports the voice ended
(seg1:3E64, tested at seg7:3C12 Part01, 3E3D Hebel01, 3F28 Part02, 406C Part03, 417B the
town, 46C1 the end; mode 3 seg7:4795 Master1, 4A53 Master2, 4B5E the end). On one screen
there is one device. A client's window has its own, which ends the same voice at other
passes, so its loop drifted from the host's. Now the host's window records its loop
(`AnnounceProgress`: the passes made, the pass in which a pass entered each state, the keys
taken and the passes made before the last; `AnnounceShow::progress`) and sends it
(`ShowState::announceProgress`, protocol 16, bounded: passes and key pass >= 0 / -1,
entries -1..). A client's loop (`StageView::LightRule::followHost`,
`AnnounceShow::followPass`) takes these exits from the record at the host's pass instead of
its device (`AnnounceProgress::left`; every such exit goes to the next state), the host's
key before the pass it came before (the original's key test, seg7:44B1 / 4B38), and makes
exactly the passes the host had made in the host frame it shows (`StageView::followHost`,
in the frame's input part, no own pass clock). It never ends by itself: the host's end
closes it (`followHostShow`). Its voices still play locally and a new one cuts
the last; the talk intervals and the cue (seg1:4071 / 414C, the show master's poses) are
the host's answers since protocol 17 (below). With the
same seed (`announceSeed`) and the same passes the light makes the same jumps and settles on
the same pass. The light's frame (licht1 / licht2) now counts the passes since it was set,
in every window: rally.exe sets record 4 with frame 0 and countdown 0 at each jump
(seg7:3D84..3DD5) and settle (seg7:3F4D..3F98, also in 45E4.. and 47AB..) and seg2:6DCB
steps every record in each pass (its loop over the 0x40-byte records); the rebuild drew it
by the window's clock since the start. A light set by a key, after the pass's step, shows
frame 0 until the next pass (unverified: where rally.exe paints between the key and the next
pass). Two-process run (dummy audio, 1024, 100 ms shots, seed 14, private analysis directory
AF3): every pair of the first announcement identical, the light on Monaco in both for its
last second (before: 59 differing pairs, the client without the light or town voice). The host's and a local window's loop are unchanged: `voiceEnded` asks the
device as before, the record is bookkeeping only (`tests/announce_show_test.cpp`: the
record, and clients with longer voices and a late record taking every exit, key and light
pass at the host's pass, in modes 1, 2 and 3). An announcement the host had begun before the
client's window started it (a reopened game) still starts at pass 0 and is closed by the
host's end.

Round mp-net-announce-poses (protocol 17): the show master's poses come from two more device
questions of the loop, the talk test seg1:4071 (`call 0x4071` at seg7:3BF3, 3F09, 404D, 42FA;
mode 3 476E, 496B; a true answer holds record 0 on frame 0 / 4 with countdown 2) and the cue
test seg1:414C (seg7:4331; mode 3 49A2; a true answer while record 0 is DS:4800 sets the rise
DS:4B1E). Both read the voice's played position, so a client's device answered them at other
passes (tester run AFT2, seed 14: 58 of 506 pairs differed, all inside the show master's box).
Every window's loop now records the answers in call order (`AnnounceProgress::talk` / `cue`,
`AnnounceCalls`: the call count, the answer at the oldest call kept and the calls since at which
the answer changed, at most 64, the oldest change dropped first). The host sends them with the
record (`ShowState::announceProgress`, bounded decoder: calls / base >= 0, base <= calls and
below it unless none, at most 64 changes, strictly increasing between base and calls, the flag 0
/ 1; the encoder refuses an invalid record). A following client asks the same questions in the
same order (its states, keys and passes are the host's, and a pose never changes which question
comes next except through the answers themselves), so it takes the host's answer of the same
call; only a call the record no longer holds (a client more than 64 changes behind) asks its
own device. The host's and a local window's loop ask their device at the same places as
before; the record is bookkeeping only (`tests/announce_show_test.cpp`: a client whose own
device talks and cues at other passes shows the host's pose in every pass; with its own
device the poses differ; `tests/protocol_test.cpp`: the bounds). Two-process run as AFT2
(dummy audio, 1024, 100 ms shots, seed 14, the full first announcement; private analysis
directory APO1): 493 pairs identical, 0 differing, the show master's box included (the 141
misaligned pairs are the set-up before the game and the run's last frame).

### Network game: Risiko, year balance, Flugzeug panel, ambient phase (round mp-net-parity2, protocol 18)

Tester report "pixel parity 2" (private analysis directory) found four differences between the
host's and a client's window; each is fixed so that both show what the hotseat window shows.

- *Risiko's slot window* (F1). The card's spin (seg7:6776 -> seg2:6426(1, 5, 0)) is never
  pending (no FinishSpin: the game is in `Phase::Risiko` while its window runs), so a
  following window (`SlotTiming::Mode::Follow`) ended its follow at once (`endFollow` before
  the lever: closed) and drew the empty Risiko window for the 8.6 s the owner's slot machine
  ran. A follower now ends a spin only when the game has left it and is not in Risiko
  (`followedSpinOver`, src/slot_timing.hpp); it takes the owner's lever, stop key and
  slide-out like any spin. rally.exe's order, verified: seg2:6426 loops seg2:65C4..667D until
  DS:A780 = 0 (its window closed) and returns; only then seg7:680B creates the Risiko window.
  So the Risiko window is drawn only after the card's slot window has been shown and has
  closed (`risikoWindowShown`), in every window including hotseat (it used to appear over the
  slot machine once the reel stopped; a presentation fix, no rule changes).
- *Year balance poses* (F2). BILANZ's loop asks the voice device whether the voice plays
  (seg1:3E64 at seg8:8D03 / 8D65 / 8DC8 / 8E85 / 8FE2, closing part 9408 / 943B / 956A / 965B)
  and whether it talks (seg1:4071 at seg8:8D2B / 9408); a client's own device answered at
  other passes, so the show master stood differently (run PF_Y: 136 pairs). As the
  announcement since protocol 17, every window records these answers in call order and the
  Enter / Escape that came before each pass (`BalanceProgress`, src/balance_follow.hpp: four
  `AnnounceCalls`, one click and one Escape call per pass); the host sends it
  (`ShowState::balanceProgress`, protocol 18, the same bounded decoder per record, passes >= 0;
  the encoder refuses an invalid record). A client's balance (`BalanceView::start(...,
  followHost)`) makes exactly the passes the host has made, applies the host's click / Escape
  before the pass they came before and takes the host's answer of each call (its own device
  only for a call the record no longer holds); its voices still play. Host and hotseat ask
  their device as before; the record is bookkeeping only (`tests/balance_follow_test.cpp`).
- *Panel distance after a client's Flugzeug* (F3). The hold of PLINFO's distance after the
  landing (seg3:3302 without seg5:607B in seg3:3277-3361, repaint after the town dialog
  seg2:1592 / 1424) was decided by `Game::flightReturnPending` when the vehicle was placed;
  at the host the remote owner's FlightReturn could be made while the host's own balloon still
  flew, so the host showed the new distance (26) and the client the held one (30, as
  hotseat). The hold now follows the window's own balloon: a Flugzeug carry (the carried
  player is the one whose turn it is, `Game::CarryEvent::turn`) marks his next placement
  (`PanelDistance::landed`). A host that had drawn its loaded game before the lobby's start had
  no distance record (the start resets it, the vehicles already stood there, no placement
  followed) and showed the live field; a started or loaded game now notes every player's field
  (`GameScreen::loadDriverSprites`; in hotseat the first placement wrote the same field).
- *Ambient animations of a resumed game* (F5). The host's world is reloaded at the network
  start before its first `setFrameHostMs`, so its ambient clock started at 0 and the first pass
  made 10 of 688 passes but reported the list as started at 0; the client could not catch up
  (beyond the 5 s bound, and from a phase the host never ran). `tickAmbient`'s list start is now
  the clock of the first pass it makes after a stall (hotseat unaffected: the value is only the
  network's `ambientOrigin`).

Two-process runs (German test data, dummy drivers, 1024, 100 ms shots, crafted saves of the
tester, isolated XDG; private analysis directory runs P2_*, classified as the tester's: REAL =
a difference that is neither a misaligned frame, a stamp lag nor a small map blob): Risiko owned
by the client (P2_R) 0 REAL (the slot window shown on both, one pair a slide step apart: lag),
by the host (P2_RH) 440 of 440 aligned pairs identical; year balance (P2_Y) 0 REAL in the 571
balance shots (2 REAL pairs are F9, the panel digit at an arrival, before the balance);
Flugzeug owned by the client (P2_F) 0 REAL (30 on both until the town dialog closes), by the
host (P2_FH) 408 of 408 identical; resumed game with Animations on (P2_A) 0 REAL (was 103,
windmills). What remains is the tester's F4 (the resting vehicle's frame phase, small blobs).
An all-computer hotseat game (4 computers, seed 21, ComputerTempo 4, 20,000 frames) logs the
same 639 lines before and after the round.

### Network game: vehicle frames, finish, victory, balance input order (round mp-net-parity3, protocol 19)

The rest of the tester's "pixel parity 2" findings and the victory, which no run had reached.

- *The resting vehicles' frame phase* (F4). Each vehicle animates in every pass (seg2:4F7D ->
  seg2:16C1, `src/vehicle_anim.hpp`); a new animation starts from frame 0 at the pass that
  selects it (seg2:2B30). A window selects it when it draws the change, so two causes gave a
  client another phase than the host. (1) A resumed game: the client drew its own default game
  (every vehicle on the start field, facing right) before the host's mirror came; the
  host's vehicles had started from pass 0 of its clock (`setFrameClock`), the client's selected
  the loaded game's facings at the mirror's pass (run P3_F4a: start 678 against 0, 429 of 430
  pairs). The client starts them again from pass 0 when the first mirror is applied
  (`GameScreen::restartVehicleAnimations`). (2) A drive whose step started or ended at another
  host frame at the client: an owner's own keys drive his window before the host replays them
  (run P3_FB: the arrival selected at pass 1683 against the host's 1686, 85 pairs). The host
  sends every vehicle's animation as its window drew it last (`ShowState::vehicleAnims`:
  key, start pass, frame and countdown, `VehicleAnimState`; protocol 19, bounded: key -1..20,
  frame 0..3, countdown -8..8) and a client's vehicle that has selected the same key takes the
  host's (`VehicleAnimation::adopt`, in `drawMapSprites`); while the keys differ (the drive
  itself, a few passes) it keeps its own.
- *The finish window's passes* (F6). ZIEL's loop seg7:3536..367C asks no device: a pass moves
  the car 2 pixels (seg7:3564), steps the records (seg7:35B6) and waits 20 ms (seg6:0CDF at
  seg7:35E0); it ends when the car is gone (seg7:3546) or DS:A29C is cleared by a key. So the
  passes made are the whole show. A client's window ran them on its own clock from its own
  start frame and was a pass off every few runs. The host sends its window's passes
  (`ShowState::finishPasses`); a client's finish (`FinishView::start(..., followHost)`) has no
  clock of its own, makes exactly the host's passes in the host frame it shows
  (`FinishView::followHost`) and is ended by the host's end, as before.
- *The victory* (SIEG, seg7:7250). Each pass of its loop (seg7:7BCD..7D6E) asks the voice device
  of SIEG.WAV whether the speaker talks (seg1:4071 at seg7:7BFF: record 10 to frame 0,
  countdown 2), whether a cue is due (seg1:414C at seg7:7C20) and, only when none is, whether the
  voice still plays (seg1:3E64 at seg7:7C2C, skipped by seg7:7C28; a cue or the end: frame 1,
  countdown 2); after pass 5000 it sends itself VK_RETURN (seg7:7D4E). The same cause as the
  year balance's poses (F2). Every window records these answers in call order
  (`VictoryProgress`, `src/victory_follow.hpp`: the passes and three `AnnounceCalls`); the host
  sends them with its window's state (`ShowState::victoryActive` / `victoryProgress`, protocol
  19, the same bounded record decoder). A client's victory (`VictoryView::start(...,
  followHost)`) makes exactly the host's passes with the host's answers (its own device only for
  a call the record no longer holds), takes no key of its own (the host's window skips, also for the
  input owner's ShowSkip, as for the other shows) and ends when the host's victory has ended. The host's end leads it to the title, which
  ends its session (`openTitle` -> `endNetworkGame`) before another state is sent, so a client
  also ends a following victory when the connection is gone. Host and hotseat ask their device as
  before (`tests/victory_follow_test.cpp`).
- *The year balance's input order* (round mp-net-parity2's open edge). BILANZ's pump
  (seg8:99AC..99DC) handles a click (DS:8D5C) and Escape (DS:A6F2 = 0: the closing part,
  seg8:925C) in the order they come; in the closing part either ends the show (seg8:984E /
  986C). The record held one click flag and one Escape flag per pass, so a host's Escape then
  click (the show ended) was replayed at a client as click then Escape (the closing part ran
  on). Now a pass records a click before its first Escape, that Escape and an input after it
  or in the closing part (`BalanceInput`, `BalanceProgress::ends`, protocol 19), and a client
  replays them in that order (`replayBalanceInput`; `tests/balance_follow_test.cpp` checks every
  order of up to four inputs in both parts).

Two-process runs (German test data, dummy drivers, 1024, 100 ms shots, the tester's crafted
saves, isolated XDG; private analysis directory runs P3_*; REAL as the tester classifies it):
Zucker card owned by the client in a resumed game (P3_F4a, the first fix only) 422 of 427 aligned
pairs identical, no vehicle difference (was 429 of 430 with another frame phase), the 5 REAL
pairs the card film's frame (the tester's F8, not taken up); card shop owned by the host
(P3_F4b) and the client (P3_F4c, both first fix only) 0 REAL, 0 frame differences in F4b; finish
owned by the client (P3_FB, final) 851 identical, 0 REAL, 1 frame-phase lag pair (was 85), owned
by the host (P3_FH) 845 of 845 identical; victory after the client's Master-Rallye finish
(P3_VB, crafted save with no stage left, final) 999 victory shots on each side, 1508 identical,
0 REAL, the victory run out to pass 5000 on both and the client's ended by the host's end.
An all-computer hotseat game (4 computers, seed 21, ComputerTempo 4, 20,000 frames) logs the
same 639 lines with the branch as with main.

### Network game: card films, subtitles, resumed mid-move saves, water cycle (round mp-net-parity4, protocol 20)

The tester's "pixel parity 2" F7 and F8, the SUBTITLE windows and one difference found on the way.

- *Card films* (F8). The FLIC window (seg7:62AA) runs on a periodic multimedia timer of the
  film's speed (timeSetEvent at seg7:6358, delay DS:8D42, flags 1); each WM_COMMAND 0x7EE
  (posted by SBTIMER's callback per tick, SBTIMER.DLL seg1:00A0..00CE: PostMessage(window,
  0x111, 0x7EE, 0, 0), confirmed by the parity4 tester)
  decodes and blits one frame (seg7:6572 -> seg7:53BF, seg7:65F0), at `loops` passes
  seg7:6619 ends it. So each machine's film ran on its own clock (run PB_B: 4 of 96 film
  pairs another frame). The host sends how many films its window started in the network game,
  whether the last one runs and its frames shown (`ShowState::filmSerial / filmActive /
  filmFrames`, protocol 20, frames bounded by `kMaxFilmFrames`). A client's film
  (`FilmView::start(..., followHost)`) has no clock: it shows exactly the host's frames
  (`FilmView::followHost`) and ends when the host's has (`followHostShow`, the same serial
  rule as the other shows; a film the host has already played is not started, channel 7 stops
  as at the host).
- *Subtitles.* The SUBTITLE window's text came from each machine's own voice device. Every
  pass of the show loops looks the text up (seg1:41EF) and shows a change (seg6:6596): ZIEL
  seg7:3BC1 / 473C, Sieg seg7:7BD9, BILANZ seg8:8CD1 / 93E6. The window now polls in the
  frame's logic (`GameScreen::updateSubtitles`, before the frame's input part, so the host's
  state of a frame carries that frame's text), the host sends the text id its window shows
  (`ShowState::subtitle`) and a client's window shows that id instead of polling
  (`SubtitleView::setFollowing / followHost`). The text is tracked with [Setup] Subtitle off
  too (drawn only when on), so a host without subtitles still sends it; each machine keeps its
  own setting (and the window's lift). Found on the way (hotseat presentation, all machines):
  those loops only compare the id with the last one (set to 0 when the window starts,
  seg7:3760 / 7269, seg8:88DA), so a change shows at once and id 0 clears the text at once;
  the two-pass hold of the intro's loop (seg7:04F2..0559) had been applied to them too
  (`SubtitleRule`, src/voice_sync.hpp; docs/formats.md "Subtitles").
- *A resumed mid-move save* (F7). A client's game is its own default game (phase 0) until the
  host's first mirror; the turn menu ONFIELD opened from it and stayed when the mirror brought
  phase 1, where the host, like hotseat, opens none (`Game::resumeLoaded`: only a spin-phase
  save runs the turn start seg2:0407, and ONFIELD comes after it from seg2:068F). A client
  opens no turn menu, a human's or a computer's, before the first mirror
  (`GameWindow::awaitingMirror`).
- *The water cycle under a show* (found in the announcement runs with subtitles, both builds).
  The cycle stands while ZIEL, Sieg or BILANZ exist (seg5:3C56(0), already rebuilt); the
  host starts its show in the frame logic before that frame's draw, a client one host frame
  later (it learns of it with the frame's input part), so its cycle had stepped once more in
  about every third show and kept another phase for the whole show (run P4_A: 514 of 514
  announcement pairs). A client's cycle also stands while the host's state has a show running
  (`GameScreen::holdCycle`).
- *F9* (the panel digit at an arrival, up to 0.6 s), reproduced in P4_A / P4_A2 (2 pairs each):
  the owner's own vehicle arrives one host frame before the host's replay of his key (4 px
  ahead), so his panel and route arrows change a frame earlier; the host-owned drive shows the
  same at the client (P4_VHE, 2 lag pairs). A consequence of the owner's window taking his keys
  at once; not changed.

Two-process runs (German test data, dummy drivers, 1024, 100 ms shots, the tester's crafted
saves, isolated XDG; private analysis directory runs P4_*; pairs compared per shown window):
Zucker card owned by the client (P4_F8) 96 of 96 film pairs identical, 409 identical, 0 REAL;
mid-move save resumed, owned by the client (P4_F7) no ONFIELD on either side (was ONFIELD at
the client only, P4_F7base), 0 REAL; year balance with subtitles (P4_Y) 618 of 620 balance pairs
identical, the 2 others a host frame apart (P4_Ybase: 2 subtitle text pairs), without subtitles
(P4_Y0) 570 of 570; finish and announcement owned by the client with subtitles (P4_A2) 515 of
515 announcement pairs and 62 of 62 finish pairs identical (P4_A2/cmp.txt, a table per shown
window; the tester's fresh game T4_A: 511 of 511 aligned announcement pairs identical, 1
misaligned); host-owned victory run out with
subtitles (P4_VH) 747 victory pairs identical, the 2 others the start and end a host frame
apart; host-owned victory ended by the host's Escape at pass 1796 (P4_VHE) 358 identical, the
client's ended with it. An all-computer hotseat game (4 computers, seed 21, ComputerTempo 4,
20,000 frames) logs the same 639 lines with the branch as with main.

### Network game: computer messages, town rows, forced sale, offer, water cycle (round mp-net-parity5, protocol 21)

The tester's "pixel parity 3" F1-F4, the final stage and parity4's open water-cycle point.

- *A computer's last message* (F1). seg6:0FB4 closes a message by itself while the player it
  asks (seg2:5C02 of DS:94E2, a player change's message: its candidate) is a computer. A client
  decided this from its mirror and closed by the host's count; when its window showed a
  computer's last message of a turn (Dr. Drago's gift, a card gift) after the host had closed it
  and the mirror had moved on to the next human, the message waited for a key no machine sent and
  held every later window and event notice (run P5_F1a/b before: the Drago gift stayed at the
  client for the rest of the run). The host now sends the notices it closed so
  (`ShowState::computerClosed`: their `Notice::seq`, the last 32, increasing; replaces the count
  `computerCloses`), and a client closes the message shown when it is one of them, whatever its
  mirror's player is.
- *The town dialog's row* (F2). seg1:5583 buys (seg1:55DB sells); a success plays Plopp02
  (seg1:5598) and sends VK_DOWN to the dialog (seg1:55A5), a refusal Zaehler2 (seg1:55D0). Where
  the command is decided elsewhere `LocalInput::act` returned false: the replaying window and the
  client's own one played Zaehler2 and kept the row. Now act() answers with the command's
  outcome on a copy of the window's game (`LocalInput::predicted`): the replayed input waits for
  the owner's point and a client's own command leaves from that state, so every machine meets the
  state the authority does; the rows after it are counted on the copy. The same for the forced
  sale (seg1:57E2) and the investment (seg8:714C, so a client no longer sends a decline after its
  investment); the forced sale's EndTurn (seg1:5748: refused while locked) is read off the state.
  These commands read only public state (cash, ownership, the property card mode, the offer).
- *The forced sale's close* (F3). After a sale that lifts the lock, seg1:5896 waits and posts
  VK_BACK twice to the dialog (seg1:58A7 / 58BB). A replaying window had not unlocked (the
  prediction above) and refused the replayed keys with Zaehler2, so the client's window stayed
  over the next turn. Every machine now posts them to its own dialog (`handleEstates`, not the
  event queue: a key that reaches the destroyed dialog is lost, which corrects the hotseat
  rebuild, docs/formats.md "Forced sale"). A forced sale or an offer a window closed is not
  opened again in the same turn while the owner's command is on its way (`forcedClosed_`,
  `investAnswered_`): the host's window and the client's had opened them a second time, and a
  client's window stayed when the next player was a computer.
- *A second offer window* (F4, "ein verrückter Professor fragt Dich"): not rally.exe's. seg8:714C
  answers the offer inside the window and nextPlayer goes on (seg2:07EF); in the hotseat rebuild
  the Invest command clears the offer at once. In a network game the offer stayed in each
  window's game until the owner's command arrived, and the window opened again (the reopen
  above).
- *The final stage's town dialog* (Q6_vic*). Not a hang: every `--press` entry, `Wait` too,
  lasts 10 frames, so the tester's Returns came 32 s apart and the dialog (open about 57 s
  after the start, after the finish) took two of them (the Kaufen tab, a purchase) before the
  run ended. Closed by Escape in time it ended the turn on both machines (P5_V_H). Those saves
  are not the last stage either: Madrid's arrival announces "Letzte Etappe, Ziel Brüssel", so
  no victory follows (victory runs: the parity3 tester's own save, T23).
- *The water cycle* (parity4's open point). A client held its cycle only for the host's
  announcement, finish, balance and victory, not OUTLINE, and only when its own show started
  later than the host's. The host now sends whether its cycle stands and at which phase
  (`ShowState::cycleHeld / cyclePhase`, from `GameScreen::cycleStands`: OUTLINE, the ZIEL
  windows, SIEG, BILANZ, seg5:3C56(0)); a client shows that phase while the host's stands.

Protocol 21 decodes the closed notices bounded (at most 32, non-negative, strictly increasing)
and the phase 0..9; the encoder refuses anything else.

Two-process runs (German test data, dummy drivers, 1024, 100 ms shots, the tester's crafted
saves, isolated XDG; private analysis directory runs P5_*): Dr. Drago's gift at a computer's
turn end (P5_F1b) no longer stays at the client (before: 79 pairs host none / client the
message), 91 identical, the 12 REAL Dr. Drago's frame phase (below); events (P5_F1a, c, d,
e, f) no message differences, REAL only the panel's field label below (c 2, e 63, f 50; in e
7 of them also up to 520 px on the map under an event message, not analysed); town purchases host-owned (P5_F2H) and client-owned (P5_F2B) 0
REAL, the selection on the next row on both; forced sale host-owned (P5_F3H) and client-owned
selling the last entry (P5_F3B) 0 REAL, both windows closed and the turn went on; investment
client-owned (P5_F4B) and host-owned (P5_F4H) one window, closed on both; OUTLINE opened twice
by either owner (P5_W_H / P5_W_B) 358 / 360 identical, 0 REAL. All-computer hotseat logs
(4 computers, seeds 21 and 77, ComputerTempo 4, 9000 frames) are the same with main (c1cb127)
and the branch, and so is the hotseat run of the forced-sale save.

Open, not changed: Dr. Drago's frames start at each window's first pass
(`GameScreen::animateDrago`), so a client's blimp or bike can show another frame (P5_F1b,
P5_F4B: 12 / 15 REAL pairs of about 200 px); the panel's field label (seg2:20CF, DS:B632) at a
turn start whose vehicle a client still draws moving (P5_F1f and the parity4 build P5_F1f_p4:
"Karten-Feld" against "Gewinn-Feld", timing-dependent, 0 in the rerun P5_F1f2).

### Network game: Dr. Drago's frames, the panel label, the card shop (round mp-net-parity6, protocol 22)

The open points of round mp-net-parity5.

- *Dr. Drago's frame phase.* His two records (the main one and the rockets / blimp) count
  their frames per idle pass (seg2:AF38 from seg2:4F7D; the countdown at seg2:B0D6), from frame
  0 when a record is set (seg2:AC89, `DragoVehicle::Running::set`). A window counted from its own
  first pass and set its records when its drive did, so a client's blimp or bike showed another
  frame (P5_F1b / P5_F4B). Every window now keeps an anchor: the records' frames and countdowns
  at the animation pass after which a record was last set (`GameScreen::dragoAnimation`, a new
  anchor also when a record went to another and back, `DragoVehicle::selections`, or Dr. Drago
  was placed anew). The host sends it (`ShowState::dragoAnim`, `DragoAnimState`: record indices
  of a table of all 46 records, frame 0..7, countdown -8..8, the pass); a client whose own anchor
  differs and that runs the same records takes it and steps the passes since on its clock
  (`DragoVehicle::adoptAnimation`), so its anchor is the host's until a record changes again. The
  anchor changes only with a record, so the host's state is not sent every few passes.
- *The panel's field label at a turn start* (seg2:20CF / DS:B632). nextPlayer seg2:07EF runs the
  events seg8:1624, with their messages, before the turn start seg2:0407 (seg2:07EF / 07F4), whose
  seg2:048A makes the first drive pass fill the label with the start field. The rebuild set the
  label at the turn change with `turnPlayer()`, the player of a message still shown from the turn
  before, and kept that field for the new turn; a client, whose message came a frame after the
  state, set the new one ("Karten-Feld" against "Gewinn-Feld", P5_F1c / e / f). The label is now
  set when the turn start is presented (`turnPlayer()` is the current player; hotseat too,
  docs/formats.md "Player info panel and text"), and a client waits for the host's turn start as well
  (`ShowState::labelTurn`: the turn whose start set the host's label).
- *The card shop.* seg3:47F1 refuses a purchase with Zaehler2 when the hand holds 8 cards or the
  cash is below the price (seg3:4823 / 4846), else Plopp02 (seg3:4861) and the card; a sale always
  plays Plopp02 (seg3:4943), clamps the selection (seg3:49EB) and posts VK_BACK when the hand is
  then empty (seg3:4A1B..4A39). Where the command is decided elsewhere `LocalInput::act` returned
  false: the client-owned shop (and the host's replay of it, and a client's replay of the host's)
  played Zaehler2 for every purchase and sale and posted no VK_BACK, so an emptied hand left the
  sale list open. BuyCard and SellCard are predicted like the town rows of round mp-net-parity5
  (`LocalInput::predicted`, on a copy of the window's game: cash, hand count and hands are shown
  to all, the shop's offer is in the mirror); the list after a sale is counted on the copy. The
  posted VK_BACK is the owner's input like any other: the other windows drop their own (the
  filter of a player elsewhere) and replay his. The selection clamp after a purchase
  (seg3:48D0: only when the count is below the selection) cannot fire after one purchase; the
  rebuild keeps none.
- *F9* (the owner's own vehicle and panel digit one host frame ahead at an arrival): not changed.
  Both machines take the frame's input after its frame logic (game_window.cpp, `run`), so the
  order of input and drive is not the cause; the cause is not found (unverified), and no small
  change was evident.

Protocol 22 decodes Dr. Drago's state bounded (records -1..45, frames 0..7, countdowns -8..8)
and the label turn from -1; the encoder refuses anything else.

Two-process runs (German test data, dummy drivers, 1024, 100 ms shots, the parity5 scenarios,
isolated XDG; private analysis directory runs P6_*; REAL as stampcmp.py classifies it, Dr.
Drago's frames and the label not in the stamp): Dr. Drago's gift (P6_F1b, the save of P5_F1b)
106 identical, 0 REAL (P5: 12); investment client-owned (P6_F4B) and host-owned (P6_F4H) 226 /
225 identical, 0 REAL (P5: 15 / 1); events (P6_F1c, e, f) 0 label pairs (P5: 2 / 63 / 50), REAL
only 6 pairs in P6_F1e: an event scene's rock at (360, 360) drawn at the client and not at the
host every fourth shot with the same scene step (seen in P5_F1e too, not analysed); card shop
with two purchases and two sales that empty the hand, client-owned (P6_S_B) and host-owned
(P6_S_H) 440 identical, 0 REAL, Plopp02 for all four on both machines and one VK_BACK
(`--net-trace` "TRACE shop"); the victory of the tester's save (left = 0) host-owned (P6_V_H)
and client-owned (P6_V_B, the same save with the players swapped) about 1000 victory shots on
each side to pass ~5000, STAT shown, 1482 / 1489 identical, 0 REAL. All-computer hotseat logs (3
computers, seeds 21 and 77, ComputerTempo 4, 9000 frames) are the same with main (c1cb127) and
the branch.

### Network game: the session test, the rockfall's scene, the drive-on in time (round mp-net-parity7, protocol 23)

- *net-session hung under a parallel ctest* (once for about 8 minutes, a tester's run 240 s to
  its timeout). A test bug, not one of the session: the host played a lost network player's
  slot on (`giveToHost`) with the choices of its own slot 0, so in that slot's forced sale it
  offered slot 0's entries (refused) and its EndTurn, which the authority accepts with the
  rule's false (the forced sale stays locked, seg1:5748) and a new revision. The game never
  ended, and every iteration sent a state and a mirror to each client: all 400000 iterations
  took minutes under load (a game takes about 3 s). Found with a copy of the test that dumped
  the game after 100000 iterations (seeds 6 and 9, revision 88436 / 90909, phase Arrived,
  slot 2 local, forced sale, cash below 0); no process could be attached (ptrace scope 1).
  The host's player now chooses for the acting slot; the client leaves at a revision (40)
  instead of an iteration, which a loaded machine reached after the game had ended (`paused &&
  handed` failed in about 1 of 25 parallel runs); every game loop ends with a failure after
  50000 iterations without a new revision, 400000 iterations or 60 s, and ctest gives the
  test 300 s. The transport, the session's loops (catchUp, drain, publish) and the host clock's
  flush were checked: each takes at least one message or step per pass.
- *A forced sale closed on a prediction whose EndTurn the host refuses.* A window closes the
  forced sale on the predicted EndTurn (round mp-net-parity5) and keeps it closed until the
  game's state ends it. Had the host refused that EndTurn (a stale revision, a state the
  prediction did not see), the forced sale stood in the game, but no window opened it again for
  that turn. Now (`PredictedClose`, src/predicted_close.hpp) the owner's machine reopens it when its
  EndTurn's answer is a refusal (or the rule's false), every other window when its state has
  reached the revision of the owner's InputDone (after his commands, protocol 11) and the
  forced sale still stands in the same turn.
- *The turn ended past a refused forced-sale EndTurn* (round mp-net-parity10, tester finding
  F1 of parity8, reproduced with an injected StaleRevision). The closed window let the stop's
  AutoEndTurn be proposed while the forced sale still stood, and `Game::endTurn` then ended
  the forced sale and the turn without the window: the reopened window stayed open at the
  owner during the next player's turn. rally.exe reaches nextPlayer (seg2:161D) only after
  seg1:4E39 has returned, which runs a human's statistics in the modal loop seg6:0FB4
  (seg1:50B0-50B4) until seg1:5748 destroys the window (DS:3FB8 != 3). Now no window proposes
  AutoEndTurn while its game has the forced sale, and the host drops a queued AutoEndTurn
  then (`HostClock::applies`): only the window's own EndTurn ends it, on every machine the
  reopened window waits for it. The investment offer has no such step: nothing but the
  window's Invest / decline (or a Würfeln, seg8:714C before the turn menu) ends it.
  The same fault injection showed a second gap: a settled forced sale closes by the two
  VK_BACK it posts to its dialog (seg1:5857 unlock, seg6:0F60(0x2EE), seg1:58A7 / 58BB), and
  every machine posted its own. Those keys are no owner input, so no InputDone followed them:
  the host's and the other clients' windows stayed closed after the refusal while the owner's
  reopened, and his next key went to their main windows (RIGHTBTN). Now (protocol 26,
  `InputKind::PostedClose`) the owner's machine posts them into its stream like a key of its
  own; the others post them at that point (replayInput), and his InputDone after the EndTurn
  lets every window reopen the forced sale with his (P10_S2: host and client close and reopen
  in the same host frames, 0 REAL pairs). A computer's posted keys are dropped as before
  (seg1:00D2).
- *An ambient object out of phase at the client after a resumed game* (P9d_D8, 7 pairs of 8
  pixels before the drive). The client started its view's ambient list a pass after the
  host's and started it again from the host's pass (`followAmbientOrigin`); that second start
  ran seg8:7FAB, which shows the listed objects' last frame, so one object stood in its last
  frame at the client only until its first run (P10_A1: the client's list at 13560 ms, the
  host's at 13540 ms, 6 REAL pairs). Now `AmbientAnimations::restartView` gives the listed
  objects' cells the tiles of the first start back and lists them anew without the last frames:
  the list runs as the host's, started once (P10_A2: 0 REAL pairs).
- *The rockfall's rock before its scene* (P5_F1e / P6_F1e: at (360, 360) at the client only).
  The client learnt of the close of the message before it (4201) with the host frame's input
  part, after its frame logic, so the event's message (5082) stood at the front for one drawn
  frame before its scene started, and `syncObstacleTiles` wrote the rock (held only while a
  scene runs or the message waits). rally.exe starts the scene before the rocks and the message
  (seg8:6E0F at 5DD1, seg6:273B at 5E72, seg6:51EA at 5EBA). Every window now also starts the
  front message's scene after the frame's input (`GameWindow::followFrontMessage`); hotseat had
  the same frame after a key or click (docs/formats.md "Road obstacles").
- *F9: the owner's vehicle ahead after a view point.* Traced: the step starts on the same
  presentation time on both machines (`--net-trace` "TRACE step", P6_V_B pres=30808); the
  difference comes from the view point stop (seg2:1DE2 / 1E35). The owner's window drives on
  when his key is held, the others when his `ViewPassMessage` has come. The host sent its own
  at the start of the next frame, so a client drove on one host frame later; a client's own
  reaches the host after its presentation delay. Both then drove the same passes per frame,
  one frame apart, until the arrival (4 px, the panel digit and the route arrows a frame
  later). Now the pass goes out right after the drive that made it (`shareViewPasses`, in the
  frame part of that host frame: a client drives on in the same host frame), and it carries
  the presentation time its frame counted the passes from (`ViewPassMessage::since`, protocol
  23); a window that learns of it later drives the passes it missed at once (at most 250), so
  the vehicle is where the owner's is from the frame it learnt of it. What remains is
  inherent: a client's own drive-on is made at its presentation of a host frame that the host
  has already shown, so the host's (and the others') vehicle stands for that frame (P7_V_B: one
  pair, 4 px, equal the next frame). Dr. Drago's trail takes only the frame's own passes.

Protocol 23 decodes the pass's time as any u32 (it is only a difference of clocks); a pass of
protocol 22 (without it) and one with a byte too many are refused.

Two-process runs (German test data, dummy drivers, 1024, 100 ms shots, the parity5 / parity6
scenarios, isolated XDG; private analysis directory runs P7_*; REAL as stampcmp.py classifies
it): rockfall (P7_F1e) 106 identical, 0 REAL, 0 scene lag (P6: 6 REAL, 20 lag); the other
events (P7_F1c, P7_F1f) 0 REAL and 0 scene lag (P6: 45 / 3 scene lag pairs), one pair each a
computer's message closed a host frame later at the client (seen in P5_F1f, not changed);
Dr. Drago's gift (P7_F1b) 103 identical, 0 REAL; the drive to the last field host-owned (P7_V_H)
916 identical, 0 vehicle pairs (P6: 1) and client-owned (P7_V_B) 916 identical, one vehicle pair
of 4 px at the view point, equal the next frame (P6: 2 pairs of 8 and 12 px at the arrival).
net-session passed 384 of 384 runs 48 at a time and four full ctest -j16 runs beside 16 more
copies in a loop (before: about 1 failure in 25 parallel runs, and the hang). All-computer
hotseat logs (3 computers, seeds 21 and 77, ComputerTempo 4, 9000 frames) are the same with
main (ca4a2c1) and the branch.

### Network game: refused predictions, a player's input in order, the host's pause (round mp-net-parity8, protocol 24)

The open points of round mp-net-parity7 and a session of three machines.

- *A refused prediction.* The windows that act on a command's predicted outcome
  (`LocalInput::predicted`) were checked. The town rows, the card shop and the forced sale's
  rows only play their sound and move the selection; the window's rows follow the state, so a
  refused command leaves no window wrong for longer than its state takes. The card shop's
  posted VK_BACK after a predicted sale that empties the hand closes only the sale list (the
  owner can open it again). Two guards keep a window closed until the owner's command is in
  the state: the forced sale (round mp-net-parity7) and the investment offer
  (`investAnswered_`, round mp-net-parity5), which stayed closed for the whole turn: had the
  host refused the owner's Invest or decline, the offer stood in the game and no window opened
  it again, and the game waited for ever. Both now use one guard (`PredictedClose`,
  src/predicted_close.hpp): the owner's machine opens the window again when its last command's
  answer is a refusal (or the rule's false), every other window when its state has reached the
  owner's InputDone and the cause still stands. Unit-tested (tests/predicted_close_test.cpp);
  no two-process run could make the host refuse (the cause below is gone, and `--press`
  cannot press twice within a round trip).
- *A network player's next input before his last one's commands.* A client sends a command
  at the revision it has seen. Its input reached the host and came back at once, so a second
  key within one round trip (about 40 ms presentation delay plus the network and a host frame)
  was handled on every machine before the first one's command had reached the host: the host
  refused the second command as StaleRevision while every window had played its predicted
  Plopp02 and moved on (a held Return in the town dialog: a purchase lost). rally.exe has one
  keyboard and handles a key on the state the last one left. The host now takes a network
  player's input only when every key press and button press or release of his before it has
  its InputDone (`NetHostSession::takeInput`, at most 512 waiting); a mouse motion needs none
  but keeps its order. Every window then handles his next input on the state his last one
  left, and his command leaves from it. Hotseat and the host's own input are unchanged.
- *A computer's message closed a host frame later at a client* (P7_F1c / P7_F1f). The host
  closes it in its frame logic (seg6:0FB4's timeout); the list of closed notices
  (`ShowState::computerClosed`) comes with the frame's input part, after the client's frame
  logic, so the client closed it in the next frame. A client now closes the message shown when
  the list names it as it takes the Show (`GameWindow::followHost`); the next message's scene
  starts after the input as before (`followFrontMessage`).
- *Dr. Drago with a drive-on from a view point.* rally.exe runs per pass the drive and then Dr.
  Drago (seg2:1C37: seg2:1C6C / 1C71). A window that learns of the owner's drive-on late drives
  the passes it missed at once (round mp-net-parity7), but Dr. Drago had run those passes with
  his holder standing, and the trail fields of the missed passes reached him frames later. A
  network window waiting at a view point for a followed driver now keeps Dr. Drago's state at
  each frame start (`DragoRewind`, src/drago_rewind.hpp, at most 400 frames, only while his
  holder, placement, form changes and Hau ab are unchanged); when the owner's pass comes it goes
  back to the frame start not after it and runs every pass since again with the holder's
  position of each pass (standing before the owner's pass, driving after it), and his frames
  stay those of the animation clock (`adoptAnimation`). Without such a state (the window stopped
  after the owner's pass) the frame's own passes take the positions of the drive's last passes
  and the missed trail fields come at the frame's first pass. Unit-tested
  (tests/drago_rewind_test.cpp); the two-process runs with Dr. Drago at the driver (P8_D_H /
  P8_D_B) did not move him (the drive is too short), so the replay itself is not seen in a run.
- *The host's pause at a client* (a session of three machines, below). When a network player's
  connection is gone the host's window asks whether a computer or the host drives on, and the
  game waits; the other clients showed nothing and stood still. The host's Show now carries the
  lost slots (`ShowState::lostSlots`, protocol 24), and a client shows the same window without
  the answers ("Das Spiel wartet, bis der Gastgeber den Fahrer einem Computer gibt oder für ihn
  weiterfährt.") until the host has answered, except while its own player's input is taken.
- *Parity6 tester's points.* The sporadic "lag:drago" (T6_F1dj, 6 px for 8 pairs): the computer's
  steps start on the same presentation time on both machines ("TRACE step"), the vehicles agree
  from the next pair on, Dr. Drago stays one pass ahead at the client; the likely cause (not
  verified) is a client frame that took two host frames at once, so a step's first frame drove
  more passes and the trail field reached him a pass earlier. Not changed. The card shop's
  selection after a purchase: docs/formats.md "Card shop" (the rebuild agrees with seg3:48D7).
- tests/player_lobby_test.cpp read a joiner's lobby state before it had arrived (about 4 of
  160 parallel runs); it now waits for it (at most 3 s).

Protocol 24 adds one byte (any value) at the end of Show; a Show of protocol 23 and one with a
byte too many are refused (tests/protocol_pause_test.cpp).

Two-process runs (German test data, dummy drivers, 1024, 100 ms shots, the parity5-7
scenarios, isolated XDG; private analysis directory runs P8_*; REAL as stampcmp.py classifies
it): events P8_F1c and P8_F1f 0 REAL and no message lag (P7: one pair each; P8_F1f's earlier
run had 7 lag:slot pairs, as P7_F1f), rockfall P8_F1e 104 identical, Dr. Drago's gift P8_F1b
104 identical, investment client-owned P8_F4B 224 identical and 7 lag:slot pairs (as T6_F4B),
town dialog client-owned P8_F2B 664 identical, all 0 REAL; the drive to the last field
client-owned P8_V_B 902 identical, 0 vehicle pairs (P7: one), and with Dr. Drago at the driver
P8_D_H / P8_D_B 923 / 924 identical (the parity7 build: 905 / 904 and one vehicle pair).
player-lobby-test passed 160 of 160 runs at once; two ctest -j16 runs beside 80 more runs of
the lobby and session tests passed. All-computer hotseat logs (3 computers, seeds 21 and 77,
ComputerTempo 4, 9000 frames) are the same with main (a5b10c3) and the branch.

A session of three machines (host, Bert and Carl as network players, a computer; the
crafted save `lan3.sav` resumed, generic turns by `--press`, Computerzüge 4, about 170 s; private
analysis directory runs P8_L*): both joined (the second joiner needs the host's second Return,
"möchte beitreten"), the computer's, Bert's and Carl's turns ran on all three; Carl's process
ended inside his move: the host's window asked, "Ein Computer fährt weiter" was refused there
(a computer takes over only at a turn's start, as documented), "Ich fahre für ihn weiter" went
on and Bert's window followed (and showed the notice meanwhile, P8_L5); the host's autosave
kept both network players, and the next start resumed it with Bert and Carl rejoining by name
and Carl's turn going on (P8_L6). The input hold was active (`--net-trace` held=1001) and each
time released within one host frame or two. Not supported then, as documented: rejoining a running
game (only a saved one was reopened; since protocol 32 it is, see "rejoining after a lost
connection"). Saving with MAIN1 was not run (the autosave was resumed).

### Network game: host frames taken at once, the card shop's cleared entry (round mp-net-parity9)

The open points of round mp-net-parity8.

- *"lag:drago"* (T6_F1dj; repeated nine times as P9_F1dj1-9 with dj.sav, seed 6: Dr. Drago 20
  px or more ahead at the client in 7 of 9 runs). Traced with `--net-trace` ("TRACE drago"
  per frame he moves, "TRACE step" with the step's absolute drive pass, "TRACE slow" for a
  frame over 100 ms): the client's frames took up to 250 ms (Debug build, screenshots every
  100 ms, a loaded machine), so it fell behind and took several host frames at once
  (`NetClientSession::catchUp`, protocol 12). Their states then reached the window together:
  a computer's step that the host's drive had started on the first pass of a later host
  frame started at the client on the first pass of the merged frame, so the vehicle did not
  stand on the field between as the host's did (P9_F1dj9: step 256->239 at pass 5241 instead
  of 5251, the vehicle 32 px and Dr. Drago 16 px ahead until the arrival); two steps in one
  merge put the vehicle on the field at once (not linked), and Dr. Drago drove up to 250
  passes towards it (P9_F1dj5). The hypothesis of round mp-net-parity8 is confirmed.
  Now the client records, for every mirror it takes, the players' fields and the host frame
  time the host's drive started from (`FieldMark`, src/vehicle_legs.hpp: a mirror of a host
  frame's first part from the frame before's time, one of its input part from the frame's
  own; `NetClientSession::takeFieldMarks`), and the window holds each step of a merge as a
  leg until that pass (`VehicleLeg::notBefore`, `GameScreen::registerStep`): every field is
  driven and every step starts on the host's pass. A frame taken alone holds nothing (its
  marks' passes are the frame's first), the host's own window and hotseat have no marks.
  The game's host sends every part's changes with that part (`setPublishInterval(0)`), which
  the marks rely on. Unit-tested (tests/vehicle_legs_test.cpp,
  tests/net_field_marks_test.cpp over loopback). Runs P9_G1dj1-9 (the same nine scenarios with
  this change): no "lag:drago" pair left (before: in 7 of 9), the remaining pairs are the
  known "lag:slot" (sampling of the slot machine's records) and single "lag:message" /
  "lag:menu" pairs; the protocol is unchanged (the marks come from the messages it had).
- *Dr. Drago's replay at a view point (`DragoRewind`, round mp-net-parity8) in a run.* The
  crafted save dr0.sav (the host's player in London, field 193, holding Dr. Drago, `drago 0 1
  9`; Bert a network player; [Setup] Views on, Animationen on): the host rolls and takes one
  step left (193 -> 163); the link passes the view point cell 84,96 (europe.pit bit 0x10,
  seg2:1DE2), his vehicle stops there, and he drives on with Left after 3.4 s. Bert's window
  waits there for the host's drive-on (ViewPass, protocol 23) and goes back one pass when it
  comes ("TRACE drago rewind first=1590 since=1590 from=1589 lead=1" in each of P9d_D6-D9).
  P9d_D7-D9 (the client's shots 48 ms later, `--shot-delay 48`, as the parity runs): 248 / 243
  / 249 identical pairs, no "lag:drago" or vehicle pair; P9d_D8 has seven REAL pairs of 8 pixels
  at the start of the resumed game (a cow's tail of the map's ambient animations, 0.7 s, before
  the drive; not part of this point, open).
- *The card shop's cleared entry (seg3:5813 sets byte +1 of the 50 entries to 0xFF; the
  selection seg3:48D0 / 48D7 / 49EE).* Traced (docs/formats.md "Card shop"): rally.exe draws no
  frame there and its Return buys from that entry (a card for almost nothing, a traced original
  bug, not rebuilt by user decision 2026-12-09: Return does nothing); the cash of the info
  line is drawn in every mode (seg3:562C / 5736), which the rebuild did only with an entry
  chosen (corrected, hotseat as well). A client shows the same: its card shop is the same
  `CardShopView` with the owner's keys in the same order on the state his last key left
  (protocol 24's input hold), and a purchase keeps the selection (seg3:48D7) on every machine.
  Not reached in a network run (buying the last copy of the last listed type needs a long
  scripted stop); unit-tested (tests/card_shop_view_test.cpp).
- *MAIN1's "Spiel speichern" in a network game (user decision 2026-12-02: only the host
  saves).* Run P9d_S1 / S2 (host, Vera Cruise a computer, Bert): the host's Hauptmenü ->
  Spiel speichern -> Ok wrote slot0.sav ("Januar (1) - Helmut Pohl - Vera Cruise - Bert", with
  Bert's network seat); at Bert's turn his MAIN1 shows "Spiel speichern" and "Neues Spiel"
  grayed, its Return only sounds (seg5:550D), and his save directory stays empty. A
  `GameWindow::command(1062)` of a client also opens nothing now (beside the grayed item).
  The run showed what the others did meanwhile: MAIN1 and its windows are the owner machine's
  own (user decision 2026-12-02), so another machine closed the replayed MAIN1 at once
  (`replayInput`) — and opened ONFIELD again in the next frame (`turnMenuDue`), where the owner
  still had MAIN1 open; with Mitspieler (1066, seg4:0804 -> seg2:51EA(0xFF)) the owner's
  SELPLAYER keys then went into that ONFIELD (P9d_M7: Down, Return opened Bert's card window
  "GESPERRT!" at Bert only). rally.exe's one screen shows ONFIELD only after MAIN1
  (seg4:0753 "Weiter spielen" or after the save dialog), and SELPLAYER is a window of the game.
  Now (protocol 25, `src/main_menu_follow.hpp`) the owner's machine sends, as an input of its
  stream, `InputKind::MainMenu` when its MAIN1 chain ends — 1066 when it opened SELPLAYER, 0
  when it is back in the game (MAIN1, the save dialog, the options and the quit question all
  closed) — and the other machines hold their turn menu from the replayed Hauptmenü until that
  input (or the turn's end, or the loss of the owner's machine) and open SELPLAYER with 1066.
  Runs P9d_M8 (host's Mitspieler: SELPLAYER on both, then ONFIELD on both; no menu at Bert
  while the host is in MAIN1), P9d_S1 (host's save: no menu at Bert until the save dialog
  closed, then ONFIELD on both) and P9d_S2 (Bert's MAIN1: no menu at the host until Bert's
  "Weiter spielen", then ONFIELD on both). The owner's replayed Q (the quit question, seg4:0259)
  no longer asks the other machines (it is the owner machine's own, like MAIN1's). Hotseat is
  unchanged. Unit-tested (tests/main_menu_follow_test.cpp). Replaced by protocol 28 (round
  mp-net-parity12, below): the others show MAIN1 and its windows.
- *The second joiner's Return in the join dialog.* Run P9d_J2 (host, Bert, Carl joining 4.5 s
  later; the LAN game listed): Carl's Return in Adresse and Port goes on to the next field and
  Down to the footer, as Bert's (screenshots after every key), and both join with Return on the
  listed game; the host asks for each joiner ("... möchte beitreten") — that is the host's
  second Return of round mp-net-parity8, not the joiner's. No change (tests/join_form_test.cpp
  covers the keys).

Protocol 25 added the input kind MainMenu (value 6, `key` 0 or 1066 only); protocol 28 reuses
value 6 as Options.

### Network game: the Risiko result's owner, first pictures of a turn (round mp-net-parity11, protocol 27)

Tester report pixel-parity-4 (runs Z4_*), checked against rally.exe:

- *F1: Risiko, a network player's dark press or win.* The CHANCE blink seg7:6A76-6ABB waits
  with seg6:0CDF (a TimerCount loop, seg6:0D25) and repaints with InvalidateRect /
  UpdateWindow only: no pump. Text 41002 (seg7:6AE3 -> seg6:51EA at 6B26) and 41003 (6B52 ->
  6B95) are shown inside the Risiko loop with DS:94E2 still the driver; nextPlayer
  (seg7:6BC2 -> seg2:06FC) comes after. So the keys of the blink reach the message window's
  pump, and seg1:00D2 (00E6 reads DS:94E2, 00EA calls seg2:5C02) passes the driver's. The
  rebuild's game has already gone to the next player when the press is scored; its window
  held the blink's input only inside `handleEvent`, after the sharing decision
  (`dispatchEvent`), which therefore asked the next player (a computer after 41002): the
  owner's machine kept his Return and closed its message alone, the host's 41002 stayed open
  (Z4_rk1); after 41003 (the driver drives on) his Return went out during the blink and closed
  the client's message the moment it appeared (Z4_risB2). Now a network window holds that
  input before the sharing decision, and `releaseRisikoInput` dispatches it again at the next
  pump, when the message (its candidate, the driver) owns the input (Z5_rk1: host and client
  show and close 41002 in the same host frames). Hotseat is unchanged.
- *F2: the panel's field line in a turn's first ONFIELD picture* (Z4_risH, Z4_cTschuessB). The
  host's label turn (protocol 22) arrives with its frame's input part, after the client's frame
  logic, so the client set its label (seg2:048A / 5AA8, DS:B632) a frame later. It now sets it
  when the label turn arrives (`GameScreen::followLabelTurn`), but only with its vehicle
  standing on its field (the start field of seg2:048A's first pass): after a resume or a
  Dr.-Drago meeting the client's vehicle could still be on its way there, and marking the turn
  then kept the last field line for the whole turn (tester, Z6_pfN / Z6_mBa); that case is
  left to the frame logic as before (Z7_pf, Z7_mBa, Z7_risH, Z7_cTschuessB/H: 0 REAL).
- *F3: the vehicle Tschüss carries.* seg3:28ED moves nobody before the balloon (seg2:04AD sets
  the flier down after it, 2CBC); up to seg2:4F7D at 2A46 the vehicle keeps its animation. The
  game's new field made the window select the drive animation for the one picture between the
  card and the balloon's start, which the balloon then kept (seen at the host, Z4_cTschuessH).
  That picture now keeps the vehicle's animation (`drawMapSprites`); hotseat had the same
  artefact (a deviation from rally.exe, corrected there too).
- *F4: Dr. Drago's pose in a client's first picture after a resume* (Z4_dp2/5/8). The host's
  anchor of his frames came with the input part as well; it is now taken when it arrives
  (`GameScreen::followDragoAnimation`). The stamp of `--shot-every` lists his frames
  (`dragopose=`).
- *F5: the turn menu after an owner's Umfeld* (Z4_umB). The host opens nothing new by itself
  until the owner's InputDone (`awaitingOwner`); the owner's window opened ONFIELD at once.
  Protocol 27: the host sends the InputDone back to the owner's machine as well, whose window
  waits for it after each own input like the host (`ownInput`).

### Network game: the owner's main menu and its windows, the obstacle question for all (round mp-net-parity12, protocol 28)

User decision 2026-12-09: while the owner (the player whose input is taken, on the machine that
opened MAIN1) is in MAIN1's save dialog, the options OPTION or the quit question, the other
machines show the same windows with the same content (selection, slot, focus), to look at only.
This replaces "the others see only the map" of protocol 25. The recomp Escape menu is not
meant. rally.exe (one screen): ONFIELD's Hauptmenü (1033) opens MAIN1 (items 1065 Weiter
spielen, 1060 Neues Spiel, 1062 Spiel speichern, 1066 Mitspieler, 1063 Optionen, 1064 Rallye
beenden, read from the menu resource); 1062 at seg4:07B8 closes MAIN1 (seg5:52AC DS:9EDE),
runs the save dialog seg8:B157(1) and opens ONFIELD again (seg2:068F at seg4:07D8); 1063 at
seg4:07E0 runs OPTION (seg1:ACDA) and ONFIELD again (seg4:07FB); 1064 at seg4:082B asks seg4:0EDF
and on No opens MAIN1 again (seg4:0851, seg5:5214 with DS:9EDE); the main window's Q asks the
same question (seg4:0259 -> 0EDF).

- MAIN1, the save dialog, OPTION and the quit question of 1064 and Q are shared like every
  window of the game (`GameWindow::windowInput`): the owner's keys, buttons and mouse go into
  his stream and the others play them in the same windows (`src/owner_windows.hpp`). Not
  shared: the title's MAIN, a quit question of the machine's own (desktop close, Alt+F4, the
  recomp menu), the lobby's questions. F8 is OPTION's eighth switch while it is open
  (seg1:B60A) and shared then.
- Without the owner's local effects: no save file at the others (only the host saves; a
  client's MAIN1 grays "Spiel speichern" and "Neues Spiel" as before, and another machine
  shows the owner's MAIN1 as his machine has it: `InputMessage::fromHost`); no option changes
  their settings (options are each machine's own, user decision 2026-12-02): OPTION opens there
  with the owner's eight switches (`InputMessage::options`, two bits each) and the toggles
  change only that window; the Wave switch's laugh (seg2:BB48) plays there as on the one
  screen. The question's Yes leaves no game there (the owner's machine leaves it; the others
  then follow the lost connection or the host's pause, and the owner's windows close with
  it: `closeOwnerWindows`). Neues Spiel (the host's) opens no title at the others: the host's
  leaving ends the network game there.
- The host's save dialog shows the host's slot labels on every machine: `InputKind::SaveLabels`
  (the nine labels as drawn, a bit per other-edition slot) follows the click that opened it in
  the host's stream; a client's SaveLabels is refused by the host.
- The owner's recomp menu over his OPTION (which opens it again with new switches after a
  change) sends `InputKind::Options` (value 6, `key` 0) with his switches; the others open
  their OPTION again with them.
- The others' own input into these windows is dropped (`viewerDrops`; OPTION clears DS:94C4,
  so seg1:00D2 would let it through). Protocol 25's hold of the turn menu and
  `InputKind::MainMenu` are gone: the others' MAIN1 stays open and ONFIELD comes after it as
  for every window.
- Input windows Options (the 4:3 stage) and Save (the dialog's box) place the owner's clicks.
- Tester audit 5 (TESTER-REPORT-pixel-parity-5, F1 / F2): the obstacle question (text 600,
  seg2:24A6: seg6:51EA type 4; answer 6 -> seg3:0E11, seg8:697C, else seg2:2527 / 2624; its
  player DS:94E2, filter seg1:00D2) was not shared (`windowInput` left out every Yes / No
  window) and was redacted for all but the acting player (`PublicState`, `encodeFor`,
  `noticesFor`). The one screen shows it and the vehicle's approach to all: it is now in every
  viewer's state and message list, and its Left / Right / Return are the owner's input like any
  other.

Runs (German data, host 1024 and Bert, 2 rounds or less): P12c_S1 / S2 (host saves; Bert shows
the dialog with the host's labels, slot and footer focus until it closes, identical pairs; only
the host's slot file written), P12c_O1 (Bert's options: the host shows his switches and toggles,
identical pairs; the host's settings file untouched, Bert's changed), P12c_Q1 / Q2 (the host's quit
question of 1064 and of Q: No reopens MAIN1 on both, Yes ends the host and Bert's window
follows the lost connection to the title, the question closed with it), P12c_Q4 (Bert's question
of 1064: No and Yes; the host shows it and closes it with Bert's lost connection, then its pause
question), P12c_obBJ / BN / HJ / HN (obstacle question, both owners, Ja and Nein: the question
and the approach on both machines, all pairs identical or misaligned). Bert's Q in the drive
phase reached no window (the host took no input of his then); the same at b501bdc, open.
Hotseat all-computer logs (seeds 21 and 77) byte-identical to b501bdc. Unit tests:
tests/owner_windows_test.cpp, tests/net_session_test.cpp, tests/public_state_test.cpp.
(Round mp-net-parity13, below: Bert's Q of P12c_Q3 fell into his slot machine, not his drive.)

### Network game: Q in the drive, the keys 1-4, this machine's own quit question, wipe and scene clocks (round mp-net-parity13, protocol 29)

- *Q of the owner.* P12c_Q3 / P12c_Q3base pressed Bert's Q while his slot machine ran (client
  and host `slot=1`; the host's `modal=1` is the slot's). rally.exe's SLOT takes the focus and
  the mouse at its creation (seg2:68CE SetCapture, seg2:68D6 SetFocus); its WM_KEYDOWN
  (seg2:6984, switch seg2:6B4A) knows only VK_BACK / VK_ESCAPE (seg2:69AD) and VK_RETURN /
  VK_SPACE (seg2:6A03) and returns 0 for every other key (seg2:6BFB, no DefWindowProc), so Q
  does nothing during the slot machine on the one screen too; the rebuild's slot block swallows
  it on every machine alike. In the drive (phase Move, standing or with a held arrow) Bert's Q
  reaches the main window's switch (seg4:0259: 0x51 -> seg4:01A6 -> seg4:0EDF) on both
  machines: P13_Q1 / P13_Q2 (o2B.sav, Bert owner: question 700 on host and client, Bert's
  Right + Return (No) closes it on both, the drive goes on to the obstacle question; all pairs
  after the join identical). No change was needed.
- *Keys 1-4* (seg4:0259 switch: 0x31-0x34 -> seg4:018B -> seg6:0DA0(key - '1', 1)): seg6:0DB7
  stores DS:1642 (the pause factor's index, DS:858E[DS:1642] = 1.0 / 1.5 / 2.0 / 3.0 at
  seg6:0E3A; saved as [Setup] Pause at seg6:0EBF) and seg6:0E11 plays MEMO01-04 (0x23 + n, on
  channel 0); nothing is drawn. The owner's key replayed on another machine changed that
  machine's pause (and with the host's, the computer waits and message timeouts the host runs
  for all). Now it plays the memo there (the one screen's sound) and sets nothing
  (`pauseKey`, `src/owner_windows.hpp`; settings are each machine's own, user decision
  2026-12-02). P13_P1: Bert's 3 in his drive: Bert's settings file `Pause=2`, the host's has
  no Pause (before, P13_P1base on 778e47e: the host's `Pause=2` too).
- *This machine's own quit question* (desktop close, Alt+F4, the recomp menu's Beenden) was
  pushed into the shared message queue. Beside the owner's question 700 shown there two
  questions stood in one queue, and the owner's replayed Return / Escape answered whichever
  was in front: this machine's own (its Yes the default: the machine left the game), and the
  host's timeout of a computer's message (seg6:0FB4) could close it. In a network game it now
  stands apart (`ownQuestionApart`, `GameScreen::ownQuestion`): drawn over everything after
  the lobby, it takes this machine's input first (before STAT too) and never a replayed one,
  shares nothing (`windowInput`), and the shared queue goes on beneath it; a second desktop
  close while it is open ends at once as before. The owner's Q / 1064 stay the shared question
  of protocol 28; one machine keeps the message window's question. P13_Q3: the host closes
  its window (own question), Bert asks Q and answers No: Bert's question opens and closes on
  both while the host's own stays (`own=1` in the trace), then the host's No closes it; the
  host goes on. P13_Q4, the other order: Bert's question open, the host's own over it, the
  host's No closes only his own, Bert's No then closes Bert's on both. `--press` gained `Close`
  (SDL_QUIT) for this.
- *Season wipe* (seg8:0E20 mode 0, `src/season_wipe.hpp`): rally.exe runs its 40 passes
  without a wait (only modes 1-5 wait seg6:0CDF(20)), so the pass time is the recomp's 10 ms.
  It ran on SDL_GetTicks on every machine; with three processes one machine drew it one strip
  apart (tester audit 5, Z8_p7). A network game's windows now run it on the host frame's clock
  (`GameScreen::wipeNow`, like the water cycle and the ambient animations); hotseat keeps its
  own clock. `GameScreen::seasonWipeActive` (the window lock of seg8:1682 / 169F,
  game_window_frame.cpp) asks the same clock (tester: on its own clock a client opened ONFIELD
  during the whole wipe, the host after it). P13_W1 / P13_W2 (2 processes, months 1 and 4, the
  tester's saves): wipe flag, menu and the map's pixels identical in every aligned wipe frame;
  P13_W3 (3 processes): wipe flag and menu identical (stamps).
- *Event scenes* (seg8:6E0F before the place's message): a client started the scene when its
  message came to its front, sometimes one host frame after the host (Z8_ne33 rain, Z8_ne57
  snow: the client one 20 ms pass behind). `ShowState::sceneNotice` / `sceneStart` (protocol
  29) carry the notice of the host window's last scene and its scene clock at the start; a
  client's scene of that notice counts its passes from there (`GameScreen::alignEventScene`,
  never later than its own clock). P13_ne33base (778e47e, seed 33, Regen at the resumed
  start: 91 `lag:scene`) -> P13_ne33b: 0 lag:scene, all pairs after the join identical; P13_ne57
  (seed 57, Schnee): likewise.
- Not changed (open): the first slot picture of a client owner's spin (Z8_st1 / Z8_l1: the
  host still shows the last pass of the previous spin for one frame) and Risiko 41003 of a host
  owner (Z8_rk5, one `lag:message` on closing): the cause is not established.

Unit tests: tests/owner_windows_test.cpp (pauseKey, ownQuestionApart / Takes, Show's scene on
the wire), tests/protocol_test.cpp and tests/protocol_pause_test.cpp (the Show's new tail).

### Network game: no cheats (2026-12-02, user decision; recomp)

Audit of what could change a network game's outcome beyond the session rules agreed at its
start, and the decisions.

- *rally.exe's cheats are name codes* (seg2:6332, called for a new game at seg4:0E71;
  rebuilt in `Game::applyNameCodes`): slot 7 (Armino Gesserti) named "Armin Gessert"
  (DS:1BB1) starts with 500,000 (DS:861E); "130663" (DS:1BBF) with 1,000,000 (DS:8626), a
  card drawn for every occupied hand slot and the name "Armin Gessert". The fan sites list
  exactly these. A network game's start (host, `PlayView::newGame(..., networkGame)`; the
  client never creates the game) applies neither, whoever sits on slot 7 and whatever his
  name; hotseat and single player keep them as rally.exe. The Verdoppeln + Flugzeug sale
  in London the fan sites also list is ordinary play and stays.
- *No key cheats in rally.exe.* No cheat or secret key sequence was found. Method: the key
  dispatchers of the window procedures (`sub ax,0x100` / `cmp ax,0x100` at seg1:0CE7,
  1231, 2333, 5D4A, AB3F, B696, seg2:6BB1, 9100, seg3:4CAF, seg6:0CAD, 1A2F,
  seg7:25EF, 50D6, 6278, 66F0, 718A, 83EE, seg8:0715, 66F6, A834, B658, the main window's
  switch seg4:0259-02C3) handle only the keys documented in docs/formats.md (arrows,
  Return, Space, Escape, Backspace, Tab, Insert / Delete, 1-4, C, Q, F1-F10); the only
  comparisons of wParam with letter or function key codes are VK_F4 (seg4:0048) and VK_F10
  (seg1:0F4B); the WM_CHAR handler seg1:234F is SBINPUT's name input; the data segment holds
  no cheat words. A hidden sequence through a jump table cannot be excluded completely
  without reading every table entry; none of the traced handlers keeps a key history.
  (seg5:4432 is no key dispatcher: a GETPALETTEENTRIES copy loop.) Of all callers of the
  string comparisons (_fstricmp seg10:22CA, LSTRCMP, LSTRCMPI) only seg2:6361 / 6397 compare
  text the user typed with constants: the name codes above.
- *Refused by the host's authority from the network game's start*
  (`Authority::setNetworkGame`, `Rejection::NetworkRule`, protocol version 6): Mitspieler
  (SwitchDriver: a remote driver would become the host's, a computer a second host
  driver), the takeover of a computer (Escape / right button, seg1:01D7; the window no
  longer plays its Elefant sound then) and the demo end. Every session rule change
  (`setRule`: [Setup] TimeOut, ComputerExtraCards, random events, Colorcycle, the map
  canvas of Tschüss / Flugzeug) is refused: the rules are those of the start. A client
  cannot send any of these (HostOnly before NetworkRule); the host's local commands for a
  network player's slot were already refused (NotOwner, stage A2), as are a client's
  commands for other slots.
- *Leaving to the title* (MAIN1's Neues Spiel 1060, a lost connection) ends the network
  game (`GameWindow::endNetworkGame`): a save loaded or a game started afterwards is
  local and never reaches the other machines.
- *Allowed (presentation or the original rules of the acting player):* the Würfeln taken
  back before the reels stop (seg2:69AD, the acting human's own roll; the result is not
  known then), the pause length keys 1-4, the animation tempo and Computerzüge (the host
  is the timing source; they change waits, not draws), zoom, overview, sound, music,
  display and controller options, the recomp menu's pages, saving at the host (the save
  is a local game when loaded). Startup options of the developer (`--press`, `--frames`,
  `--seed`, `--computer-cards`, `--net-port` ...) act before a network game exists or as
  local input, which passes the authority like any key.
- *No look ahead at the computers (protocol 14):* a client never gets a computer's plan; its
  card press, town, shop and sale steps reach the client one by one as the host's window
  makes them (`ComputerStepMessage`), after the host's screen has shown each. A client never
  sends the message, and the host ignores one from a client.
- *Open for the user's confirmation:* whether saving at the host during a network game
  shall stay allowed, and whether the take-back of the Würfeln shall stay for network
  players.

### Stand B4a (2026-12-01): the network session (no window yet)

Stage B4 is split: B4a is the running game over the network without SDL
(`src/net_session.hpp`), B4b the client's window, the host window's pause notice, the
player names in the lobby and the two-process smoke run.

- Host (`NetHostSession`): takes each client's Command into the authority as that
  client (`Command::client` is set from the connection, whatever the client wrote) and
  answers with an Ack; a step of the host's clock that waits for a client's view is
  announced to that client once (`Pending`, protocol version 3) and its
  `PresentationDone` goes to the clock; after every change (revision or new messages)
  each client gets its PublicState (`PublicSnapshot`) and the messages made since,
  filtered for it (`noticesFor`). The messages are collected as the game makes them
  (`Game::setNoticeTap`, not copied with a game), before the host's window takes them.
- A client whose connection ends pauses the game (`paused()`, a note for the host's
  user) until the host hands his slot to a computer (`giveToComputer`: the status byte
  2, `Authority::assignComputer`; only where a computer can take a turn over, i.e. not
  inside the lost player's own move) or plays it himself (`giveToHost`).
- Client (`NetClientSession`): sends commands for its seat (the authority refuses them
  when another slot acts) at the revision it has seen (`kAnyRevision` for Step and the
  Risiko keys), keeps the Acks, the messages, the last PublicState and its revision,
  and answers Pending with PresentationDone.

`tests/net_session_test.cpp` plays complete games (one stage: start, the destination,
the Master-Rallye's end) over loopback in one process: the host's game with its own
human, two network players and a computer; the host's clock waits for the network
players' views (Network policy) and the bots play by what they see (the clients by their
PublicState). At the end each client's state is byte-identical to the host's PublicState
for its slot at the same revision. A fourth game loses a client: the game pauses until
the host hands the slot over, and finishes. It runs clean under TSan.

### Stand B4b1 (2026-12-01): the client's mirror and the cues

The client's game window reads a `Game` everywhere (the game screen, the dialogs, the
computers' replays), not a TableState. So the host sends each client, besides its
PublicState, a mirror of its game (`Mirror`, protocol version 4): the snapshot of a copy
with everything the slot may not know replaced (`SnapshotCodec::encodeFor`) — the
generator reset, the deck reduced to one card of each type left (the shop's offer) at
shuffled positions with the rest taken (neither the next card nor the deck's content, and
every hand as the host has it (since 2026-12-02; before, placeholders of their size), no
undo text (since protocol 15 a placeholder `Game::kMirroredRollUndo` for a roll that can be
taken back, see "pixel parity" below), no viewer log, no countdowns (the obstacle question for every slot since protocol 28)
and only the slot's own investments. `PublicState(mirror, slot)` equals
`PublicState(host, slot)`. The client applies it (`applyMirror`) keeping the messages and
cues its window has not taken yet, and gets the host's messages (`Notices`) and the
sounds, card films and music cues (`Cues`, public like the card films of the hotseat
game) into the mirror's queues with their sequence numbers (`Game::setCueTaps` collects
them on the host as the game makes them). The client never simulates: its mirror only
changes by the host's snapshots. `tests/net_session_test.cpp` checks after complete games
that each mirror shows the slot's PublicState, every hand as the host's,
a deck of the offer's size and another generator, and that messages and sounds arrived;
`tests/protocol_test.cpp` covers Pending, Mirror and Cues.

### Stand B4b2 (2026-12-01): the client's window, the host's pause

- Client: when the lobby says the game starts, the window becomes the mirror's window
  (`game_window_net.cpp`): `NetClientSession` keeps `play_.game()` as the host's mirror;
  `LocalInput` sends the own slot's inputs to the host and drops the others'
  (`setRemote`); the clock runs with the Mirror policy (a proposed step only answers the
  host's Pending for it, the game never steps itself). Every slot but the own one counts
  as played elsewhere (`GameWindow::elsewhere`, where the window asked
  `Game::isComputer` before): no input, no dialogs of their stops, their messages close
  by themselves, their slot machine follows their player's window
  (`GameScreen::setFollowSlots`, since round mp-net-turn2; a computer's runs by itself)
  (their hand stack was drawn as card backs until the user's decision of 2026-12-02 made
  the hands public again). A client
  saves nothing. A lost connection returns to the title.
- Host: the clock runs with the Network policy, `NetHostSession` runs every frame, the
  network players' slots count as played elsewhere and their slot machines follow the
  client's (the keys are pressed at the client, whose view the host waits for). A lost
  client opens the question in the lobby window's style: "Ein Computer fährt weiter"
  (only at the start of a turn) or "Ich fahre für ihn weiter"; the game waits meanwhile.
- Bandwidth, measured with the German retail data (700 fields, 115 towns, a computer
  game of four, every 50th step): a Mirror frame about 47 KB, a PublicSnapshot frame
  about 16 KB, per change and client; the host sends at most one of each per frame.
- Smoke with two real processes (dummy video driver, `--press` scripts, private analysis
  directory): the host opens the lobby, the client joins at 127.0.0.1 by the pad's
  address wheel, the host confirms him, gives him driver 1 and starts; the client rolls
  (Würfeln, the lever, the reels), the host's clock waits for his slot window, the move
  starts and he drives; both windows show the same panel (destination, 3 steps left,
  the field). When the client process ends, the host shows the pause question.

### Stand B4b3 (2026-12-01): names, questions, early answers, hardening

- Lobby: a name row ("Dein Name", host and joiner) takes typed text and the on-screen
  keyboard (pad A / Return on the row) with SBINPUT's rules (`appendNameText`,
  `eraseNameChar`, 18 characters); the joiner's name goes in his Hello, the host's on
  his driver. Escape (or Abbrechen) with connections asks "Lobby schließen?", and Start
  over a running game asks "Laufendes Spiel beenden?" (Yes / No in the lobby's style).
  The host refuses joiners when seven are confirmed ("das Spiel ist voll"), tells a
  joiner still waiting at the start "Das Spiel hat begonnen.", and closes a connection
  without its Hello after 10 s (keepalives do not count). Addresses: a missing port
  (`127.0.0.1:`, `[::1]:`) and anything `inet_pton` does not take (`1.2.3.4:5:6`, names)
  are refused.
- A step the client's window reaches before the host's Pending for it is remembered
  with the client's revision and answered as soon as the Pending (which now carries the
  host's revision at the proposal, protocol version 5) arrives with a revision no newer;
  the reverse order answers at the next proposal. Neither waits for the host's timeout
  (`tests/net_session_test.cpp`, both orders).
- The host bundles the clients' updates: state and mirror only when the game changed,
  at most every 50 ms (about 20 mirrors, i.e. under 1 MB, a second per client with the
  German data), messages and cues in the same bundle and order.
- Messages carry the player acting when they were made (`Notice::actor`); the filter
  uses it, so a question or a card picture made in one player's turn never reaches the
  next player when the update goes out after the change.
- The mirror carries no computer plans (route, card, town, shop and sale plans: they
  tell what the computers do next; the client's window shows their results and, protocol
  14, each of their window steps as the host's window makes it), no event
  places (`places_` index the place tables cyclically and would tell the next place;
  the window takes an event's place from its message) and no event hold
  (`events_.hold`). `events_.turns` stays: every player sees the number of player
  changes, the music follows it.
- Known and accepted (original rule): the slot machine's results come from the MS C
  generator (`rand()`, a 32-bit LCG with 15 visible bits); a player who records enough
  results could reconstruct its state and predict draws. The host never sends the
  generator; the rule itself is rally.exe's.
- `tests/net_session_test.cpp` also sends forged commands from a client (other slots,
  other clients, any kind) during complete games: none is accepted.

User decisions of 2026-12-01 for A3-A5: the host waits only for the affected or acting
player (where rally.exe waits for a human), not for every client; skipping the year
balance or a scene is the host's alone and applies to all (changed 2026-12-09: the input
owner too, protocol 30); Risiko counts the press at
its arrival at the host (replaced 2026-12-02 by the user: the press counts on the player's
own screen — his window's light loop decides, the host's RisikoTick waits for his window,
`HostClock::waitsFor`); played cards and card films are public as in hotseat. Changed
2026-12-02 (user decision): hand cards are public too — a network game shows what the
hotseat screen shows; the remaining redactions have other reasons (the generator and the
deck order tell coming draws, the countdowns and computer plans tell coming events,
rally.exe shows no other player's investment, the viewer log names drawn cards). Since
protocol 28 the obstacle question is shown to all (the hotseat screen shows it; only the
acting player's input answers it).

### Presentation draft (2026-11-24, not implemented)

A design draft discussed with the user; it is not a commitment and nothing of it
exists yet. It keeps the original windows unchanged and adds network play as a
recomp feature.

- **Entry:** through the recomp menu (Escape / F8), "Host game" / "Join game".
  The original menus come from the language file and stay unchanged.
- **Lobby:** a window in the original style (wooden border, SBBUTTON buttons,
  game font), modelled on the player setup's eight slots. Each slot is local
  human, remote human, computer or open; the host assigns slots and starts the
  game. Joining shows whether protocol version, `kRulesRevision` and the
  gameplay data manifest match.
- **During play:** everyone sees the active player's turn live (slot machine,
  driving, horn, events, announcements, year balance). Only the owner of the
  active slot can act; others see whose turn it is. Each client receives only
  its own hand cards. A player affected by another's action (target choice,
  Punch, Fiskus, Risiko, investment offers) gets the original message or window
  on his own screen; the game waits for him where rally.exe waits for a human.
- **Disconnects:** pause with a waiting notice; rejoin with the session identity
  and an authoritative snapshot; the host may hand the slot to a computer player
  only by explicit choice.

Open decisions for the user before implementation: chat (none, text, or the
show master's phrases as emotes), spectators without a slot and a per-turn time
limit (none, the original `[Setup] TimeOut`, or configurable). Internet play uses
the host-code relay (delivery order, step 5).

## Save files and event history

Use a versioned native save format, independent of whether original saves are
eventually decoded. Include game/rules versions, original-data identity, revision,
players, current phase, rule settings and random state. Write snapshots atomically
and rotate autosaves. Reconnect credentials are private session data and must not
be exposed in a shared replay or public diagnostic log.

Record ordered accepted actions and resolved game events for a readable financial
and event history. Replays and diagnostics can build on this log; a full replay
feature is deferred until state transitions and version compatibility are tested.

## Usability scope

- Scalable interface, window/fullscreen support and readable text on modern displays.
- Adjustable animation speed, fast AI presentation and reduced motion.
  The user endorsed adjustable tempo; see the
  [proposed controls, timing boundaries and implementation handoff](animation-tempo.md).
- Autosave history and restore points.
- A readable record of money changes and events with their causes.
- Symbols or patterns in addition to field colors.
- One master volume and separate music, effect and speech levels (implemented,
  user decision 2026-11-30); the sound sets carry measured playback gains
  (docs/pause-menu.md, docs/soundtracks.md "Levels").
- Preserve hotseat alongside LAN and eventual Internet play.
- Remappable controller bindings with reset to defaults (implemented: every pad
  button on the recomp menu's Steuerung page, `[Gamepad]`, for all pads). Keyboard
  keys stay fixed by user decision.
- Full controller navigation through menus, route choices and dialogs, with clear
  focus indicators (implemented, with an on-screen keyboard for names). Route every
  input device through the same game commands.

Original rules are the baseline. Balance changes, new events and changed turn
limits belong to an explicit ruleset selected by the host and stored in saves.
Visual and audio preferences belong to each local client, not the shared ruleset.

### Feature backlog

Entries are planned and unimplemented unless the table says otherwise. Start them
once the recovered gameplay or rendering layer they depend on exists.

| Priority | Feature | First acceptance target |
| --- | --- | --- |
| Early | Key rebinding | Rebind an action, persist it across restart, detect conflicts and restore defaults. *Implemented for pad buttons (a taken button is swapped); keyboard keys stay fixed.* |
| Early | Financial and event history | Show turn, player, amount, cause and resulting balance from authoritative events. |
| Early, after scene timing separation | Animation tempo | Original/2×/4× presentation, persistent local preference, unchanged game outcomes and input deadlines; [handoff](animation-tempo.md). *Implemented: Animationstempo 1× / 2× and Computerzüge 1× / 2× / 4×.* |
| After input actions exist | Controller support | Complete a turn and navigate every required dialog without a mouse; handle disconnect without submitting actions. *Implemented.* |
| After scene/UI separation | Optional shader presets | Toggle effects at runtime, keep text readable and support an effects-free fallback. |
| After suitable layers exist | Subtle parallax | Move background layers independently while board positions and hit targets remain aligned; honor reduced-motion settings. |
| After save/event stability | Replays | Replay a saved initial state and recorded outcomes to the same final state; reject incompatible versions clearly. |
| After road graph and rules are verified | Optional route planner | Highlight legal routes, distances and known costs using recovered rules; allow the assistance to be disabled. |
| After action semantics are verified | Context help | Explain fields, cards and available actions, including known financial consequences; distinguish certain effects from random outcomes. |
| After complete state snapshots | Decision checkpoints and undo | Offer optional single-player undo at defined decision boundaries; multiplayer undo requires unanimous consent and an authoritative state revision. |
| After network turn ownership | Turn notification | Provide an optional visual or audible notification when a local player becomes active, respecting local sound preferences. |
| After multiplayer saves | Resume together in lobby | Load a shared saved session, explicitly reassign player slots and confirm ownership before resuming. |
| After authoritative event history | End-of-game statistics | Display wealth over time, stage wins, property income and largest gains/losses from recorded events. |
| After original rules are validated | Optional rule variants | Offer clearly labelled shorter games or changed starting conditions; agree settings in the lobby and persist the ruleset in saves. |

These entries capture the discussed ideas, not a commitment to implement all of
them before the original game is playable. Context help and route planning are
preferred next usability candidates once their underlying data is verified.
An undo policy must address already revealed random outcomes and must not become
an unrestricted reroll mechanism. Treat assistance and undo settings that affect
competitive play as shared session options agreed by the players.

For implementation, split these into focused issues with the relevant acceptance
target and dependencies. This document is the current backlog; creating issues
must not imply that any feature is already implemented.

## Optional graphics

Keep a crisp, unfiltered presentation as the default. Preserve indexed palettes
when decoding original data; reproducing original water and seasonal effects is
part of reconstruction, with details still to be verified.

Candidate enhancements, in order of usefulness:

1. Pixel-aligned rendering and optional integer scaling with letterboxing. Scale
   text independently so it stays legible. Translate pointer coordinates through
   the same camera transform used for rendering. *Implemented:* `[Display] TextSmoothing` (F12)
   0 Original (TTF solid, no anti-aliasing, as GDI text on 256 colours), 1
   anti-aliased at canvas size (default), 2 anti-aliased at the output resolution:
   `TextRenderer` rasterises at the renderer's logical-size scale and draws into
   the canvas rectangle, positioned by the canvas-size extent so layout and line
   breaks do not change. The options window shows it as a labelled line between
   stop and star (a click cycles it). Neither F11 nor F12 is used by rally.exe:
   the main window handles the keys of seg4:0259 and SBBUTTON forwards only
   F1–F10.
2. Optional subtle water highlights, weather overlays and a CRT/scanline preset.
   Isolate scene effects from interface text. Bloom, strong smoothing and distortion
   should never be required to read the original pixel art.
3. Restrained parallax on newly separated background clouds or menu layers, if
   suitable assets and layer boundaries exist. Do not shift roads, board fields,
   towns or input targets independently: their alignment conveys game rules.

Parallax cannot be recovered from a flat overview picture without additional
layers or masks. Additional art is a separate task. Do not assume those layers
exist in the original files.

Render the world and interface separately when adding effects. A future GPU
backend may implement shaders behind a presentation interface; the current SDL 2D
renderer (accelerated where available since round perf-stutter, otherwise software;
`SDL_RENDER_DRIVER=software` forces the latter) has no programmable shader
pipeline. Retain an effects-free
fallback and headless simulation tests. No GPU API is chosen at this stage.
Allow all added motion, flashes and camera movement to be disabled. Cosmetic
animation may vary across clients without changing gameplay or network traffic.

## Acceptance criteria as systems land

- The same accepted command sequence produces the same authoritative state across
  save/load; invalid or duplicate commands leave state unchanged.
- Simulation can run without a desktop, GPU or audio device.
- Test host/client revision agreement, reconnect snapshot recovery, incompatible
  data rejection, and several player slots sharing one connection.
- Rendering speed, effects and input scaling never alter random results, finances,
  turn ownership or route selection.
- Describe features as implemented only after their respective paths are verified.
