// SPDX-License-Identifier: GPL-3.0-only
// Audio cues of round "audio cues": the blocked hand's Sfx08 starts with its message
// (seg2:0B8D before seg6:51EA at 0BA1), and the background music changes of a stop and
// the year balance (seg1:275E at seg2:13E2, 153D, 07D4 and seg4:0EB5; src/stop_order.hpp).
#include "game.hpp"
#include "save.hpp"
#include "stop_order.hpp"

#include <cstdio>
#include <sstream>
#include <string>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static Board ring(std::vector<Town>& towns) {
    Board b;
    b.fields.resize(13);
    for (int i = 0; i < 13; ++i) {
        Field& f = b.fields[size_t(i)];
        f.x = uint8_t(i * 10);
        f.kind = 1;
        f.next = {Field::kNone, int16_t((i + 1) % 13), Field::kNone, int16_t((i + 12) % 13)};
    }
    b.fields[0].kind = b.fields[12].kind = 6;
    towns.resize(2);
    towns[0].name = "London";
    towns[1].x = 120;
    towns[1].name = "Rom";
    return b;
}

// Sets the flags of player 0 through the save, as the game would have them.
static bool setFlags0(Game& g, int flags) {
    std::istringstream in(SaveCodec::encode(g));
    std::string out, line;
    while (std::getline(in, line)) {
        if (line.rfind("player 0 ", 0) == 0) {
            std::istringstream p(line.substr(9));
            int status = 0, old = 0, field = 0;
            p >> status >> old >> field;
            line = "player 0 " + std::to_string(status) + ' ' + std::to_string(flags) + ' ' + std::to_string(field);
        }
        out += line + "\n";
    }
    std::string error;
    return SaveCodec::decode(g, out, error);
}

static void blockedCards() {
    std::vector<Town> towns;
    const Board board = ring(towns);
    Game g(board, towns, 2, 0, 11);
    g.setRandomEvents(false);
    CHECK(g.currentPlayer() == 0 && setFlags0(g, kFlagCardsBlocked));
    g.takeNotices();
    g.takeSounds();
    CHECK(!g.openCardWindow());
    const auto notices = g.takeNotices();
    const auto sounds = g.takeSounds();
    CHECK(notices.size() == 1 && sounds.size() == 1);
    if (notices.size() == 1 && sounds.size() == 1) {
        CHECK(notices[0].text >= 1020 && notices[0].text <= 1022);
        CHECK(sounds[0].channel == 5 && sounds[0].sound == 15);
        CHECK(sounds[0].afterNotice == notices[0].seq); // with the message's opening
    }
    // Without the flag the window opens: no message, no sound.
    Game open(board, towns, 2, 0, 11);
    open.takeNotices();
    open.takeSounds();
    CHECK(open.openCardWindow() && open.takeNotices().empty() && open.takeSounds().empty());
}

static void stopMusic() {
    // seg2:13E2 after the reward's message (seq 4): not while it is open or still queued.
    CHECK(!noticeClosed(-1, -1, 10));
    CHECK(!noticeClosed(4, -1, 4)); // not taken yet
    CHECK(!noticeClosed(4, 4, 5));  // open
    CHECK(!noticeClosed(4, 3, 5));  // an earlier message still open
    CHECK(noticeClosed(4, -1, 5));  // closed, nothing open
    CHECK(noticeClosed(4, 5, 6));   // a later message open
    // seg2:153D: after the announcement and Dr. Drago's placement (seg2:9C97, no wait).
    CHECK(!announcementMusicOver(true, false));
    CHECK(!announcementMusicOver(false, true));
    CHECK(announcementMusicOver(false, false));
}

// seg2:0D1E-0D30: a computer's Return waits seg6:0F60(1000), 31 passes of 20 ms, before
// the field; the game marks it in the sound order (pauseMs), a human's Return does not.
static void computerReturnPause() {
    std::vector<Town> towns;
    const Board board = ring(towns);
    Game g(board, towns, 2, 0, 11);
    g.setRandomEvents(false);
    CHECK(g.setComputer(0, true));
    g.takeSounds();
    int pauses = 0;
    for (int guard = 0; guard < 50 && g.currentPlayer() == 0; ++guard) {
        g.runComputerTurn();
        for (const SoundCue& c : g.takeSounds())
            if (c.pauseMs) {
                ++pauses;
                CHECK(c.pauseMs == 620 && c.channel == -1);
            }
    }
    CHECK(pauses == 1); // its one arrival
    Game human(board, towns, 2, 0, 11);
    human.setRandomEvents(false);
    human.takeSounds();
    human.pressReturn(true);
    for (const SoundCue& c : human.takeSounds()) CHECK(c.pauseMs == 0);
}

int main() {
    blockedCards();
    computerReturnPause();
    stopMusic();
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
