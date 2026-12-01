// SPDX-License-Identifier: GPL-3.0-only
// Presentation order of the windows at a stop (no SDL; round "stage win order"). rally.exe
// runs every window of a field action synchronously (docs/formats.md "Order of the windows
// at a stop"): at a reached destination the finish ZIEL (seg7:2628), then the reward's
// message (seg6:51EA), then the town dialog ESTATES (seg1:4BDD), then the announcement
// (seg7:372F) and only then the forced sale (seg1:4E39) and the player change (seg2:06FC).
// Game decides the rules at once; these gates keep the window from showing a later window
// behind an earlier one.
#pragma once

#include <climits>

namespace dtvr {

// What the game window knows about the sequences of the current stop.
struct StopSequences {
    bool finishDue = false;       // Game::finishSerial not shown yet, or ZIEL still running
    bool announcementDue = false; // Game::announceSerial not shown yet, or its window running
    int finishNotice = 0;         // Game::finishNotice: the reward's message and later ones
    int announceNotice = 0;       // Game::announceNotice: notices after the announcement
    // Dr. Drago's travels: rally.exe waits for them (Hau ab seg2:B55E, the form change
    // seg2:B454) before the code that follows makes its messages.
    bool dragoHandOverDue = false, dragoFormChangeDue = false;
    int dragoHandOverNotice = 0, dragoFormChangeNotice = 0;
    // The balloon of Tschüss / Flugzeug (seg3:28ED): the player change and the Flugzeug's
    // town come after the flight.
    bool carryDue = false;
    int carryNotice = 0;
};

// Notices numbered at or above the result wait for the sequence that precedes them.
inline int noticeLimit(const StopSequences& s) {
    int limit = INT_MAX;
    if (s.finishDue && s.finishNotice < limit) limit = s.finishNotice;
    if (s.announcementDue && s.announceNotice < limit) limit = s.announceNotice;
    if (s.dragoHandOverDue && s.dragoHandOverNotice < limit) limit = s.dragoHandOverNotice;
    if (s.dragoFormChangeDue && s.dragoFormChangeNotice < limit) limit = s.dragoFormChangeNotice;
    if (s.carryDue && s.carryNotice < limit) limit = s.carryNotice;
    return limit;
}

// The window state that a modal window of rally.exe waits for.
struct ModalState {
    bool moving = false;        // the drawn vehicle has not reached its field
    bool messageOpen = false;   // the message window (seg6:51EA -> 0FB4)
    bool noticesQueued = false; // notices (or films) the window has not shown yet
    bool filmDue = false;       // a FLIC queued or running (seg7:62AA)
    // The balloon of Tschüss / Flugzeug (seg3:28ED) flies: nothing after the handler runs
    // before it returns (seg3:2D16), e.g. Flugzeug's arrival at seg3:3277 ff.
    bool carrying = false;
};

// seg2:131D / 11DF: the finish starts when the vehicle stands on the destination and the
// messages before the arrival have been closed (they are modal).
bool finishMayStart(bool due, const ModalState& m, bool noticesBeforeFinish);

// seg2:141A / 1588 -> seg1:4BDD: the town dialog of a human stop opens once per stop,
// after the finish and the reward's message (seg2:1297 / 13D0 return only when closed).
bool townDialogMayOpen(bool shownThisStop, const StopSequences& s, const ModalState& m);

// seg2:1453 / 1486 -> seg7:372F after the town dialog: the finish is over, the town dialog
// closed and the messages before the announcement have been shown.
bool announcementMayStart(bool due, const StopSequences& s, const ModalState& m, bool townDialogOpen,
                          bool noticesBeforeAnnouncement);

// A computer's next step (Game::computerAdvance) waits for the notices the window has
// not shown yet: rally.exe shows a field's message modally inside the field action, e.g.
// a money field's seg6:51EA at seg2:0F05 / 1095, and reaches seg1:4E39 and nextPlayer
// seg2:06FC (seg2:1618 / 161D), whose player change repaints the info panel, only after
// it has been closed. Without the wait the stop's end ran in the frame the arrival's
// pause (seg2:0D1E) ended, before the window took the message (round computer-turn-bugs).
inline bool computerStepMayRun(bool computerControls, const ModalState& m) {
    return !computerControls || !m.noticesQueued;
}

// Windows that follow the stop (the year balance seg8:88C6 and STAT seg1:972F inside
// nextPlayer, the forced sale seg1:4E39 at seg2:1618, the victory seg7:71C4) wait until
// the finish and the announcement have run.
inline bool stopSequencesDone(const StopSequences& s) {
    return !s.finishDue && !s.announcementDue && !s.carryDue; // nextPlayer follows the flight (seg3:2CFC)
}

// Music of a stop (seg1:2A30 plays a cue, seg1:275E starts the next background piece;
// neither draws a random number). The cues the window starts with the windows are
// Z1 / Z2 before the finish (seg2:12D8), A1 before the stage announcement (seg2:1449 /
// 147C) and the start announcement (seg4:0E8A), A1 before the year balance (seg2:0788).
// The background follows:
//  - at a stage with stages left, the reward's message after the finish (seg2:13D0 ->
//    13E2); after the Master-Rallye's finish nothing (seg2:11C5 .. 12B4, the victory's
//    "S" follows, seg7:71DC);
//  - once the stage announcement and Dr. Drago's placement have run (seg2:1453 / 1486 ->
//    146D / 1535 -> 153D), the start announcement too (seg4:0E94 -> 0EB5);
//  - when the year balance BILANZ has closed (seg8:88C6 -> seg2:07D4).
struct StopMusic {
    int afterNotice = -1;      // 275E once this notice has been closed, -1 none
    bool afterAnnouncement = false; // 275E once the announcement and the stop's rest are over
};

// `notice` has been closed: every notice up to it was taken and none is shown any more.
// `shown` is the sequence of the open message (-1 none), `taken` one past the highest taken.
inline bool noticeClosed(int notice, int shown, int taken) {
    const int settled = shown >= 0 && shown < taken ? shown : taken;
    return notice >= 0 && settled > notice;
}

// The announcement window is gone and Game has run the stop's follow-ups: Dr. Drago's
// placement seg2:9C97 places him at once (9BAE, 4CEB, B477, 9CF9 -> 4C7D / 3260 ->
// seg6:26B6, no message pump or wait), and seg2:153D follows it directly.
inline bool announcementMusicOver(bool announcementActive, bool followUpPending) {
    return !announcementActive && !followUpPending;
}

} // namespace dtvr
