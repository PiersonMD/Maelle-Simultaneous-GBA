/*
    Copyright 2026 michyprima

    This file is part of Maelle.

    Maelle is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License
    as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later
    version.

    Maelle is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied
    warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more
    details.

    You should have received a copy of the GNU General Public License along with Maelle. If not, see
    <https://www.gnu.org/licenses/>.
*/

#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <vector>

class Core;
class WorkerThread;

// A virtual link cable between GBA cores in the same process (see gba_link.cpp). The cores all run for the same short
// slice of time and then wait for each other, so they stay in step and transfers reach every player at the same moment
// of their emulated time; with three or four players, some of them can run their slices on helper threads on other CPU
// cores at the same time as the others
class GbaLink {
public:
    static const int MAX_PLAYERS = 4;

    // A turn is one GBA scanline, or a few of them when turnLines is set to more
    static const uint32_t QUANTUM = 308 * 4;
    static const uint32_t QUANTA_PER_FRAME = 228;

    // Plug a core in as the next player, the first being the parent; returns false when the cable is full or the core
    // isn't in GBA mode
    bool connect(Core *core);
    void disconnectAll();

    int count() const { return playerCount; }
    Core *player(int i) const { return players[i]; }

    // Run every player for one turn and then deliver transfers that were started; when the players are spread over
    // threads unevenly, this runs until player 1 has had one more turn, while the others can be a turn ahead or behind
    void runQuantum();

    // Stop the helper threads taking turns and bring every player to the same turn, with every transfer handed out,
    // so the cores can be looked at or changed from this thread; runQuantum carries on from there
    void settle();

    // What the cable's other ends show the port of a player, as they were at the end of the last turn
    bool allMulti(int id) const;
    bool partnerSo(int id) const;
    int partner(int id) const;

    // Scanlines in a turn, set before plugging in the first core; a divisor of 228, at most 4 for two players, 6 for
    // three and 4 for four (which leaves a turn of slack, see pipelineSlack), so a turn stays shorter than any
    // Multi-Player transfer and transfers keep their timing exactly. Fewer, longer turns mean the threads wait for each
    // other less often, while Normal transfers and what the other ports show can lag by up to a turn
    int turnLines = 1;
    uint32_t quantum() const { return QUANTUM * turnLines; }
    uint32_t quantaPerFrame() const { return QUANTA_PER_FRAME / turnLines; }

    // How many CPU cores three or four players are split over, 1 to 3: the calling thread's, then helper threads on
    // cores 2 and 0. The calling thread keeps the most players, since on Wii U its core 1 has the most cache. Two players
    // always run on the calling thread
    int threads = 2;

private:
    static const int MAX_HELPERS = 2;

    Core *players[MAX_PLAYERS] = {};
    int playerCount = 0;
    uint32_t quanta = 0;

    // The other players' port levels each player sees, taken between turns, so a player's view doesn't depend on how
    // far another thread has got through the same turn
    std::atomic<bool> multiSeen[MAX_PLAYERS] = {};
    std::atomic<bool> soSeen[MAX_PLAYERS] = {};

    // Helper threads, each running its players from to to - 1 for every turn the calling thread starts
    struct Helper {
        WorkerThread *thread = nullptr;
        int from = 0, to = 0;
        std::atomic<uint32_t> done{0};
    };
    Helper helpers[MAX_HELPERS];
    int helperCount = 0;
    uint32_t helperFrom = 0;
    std::atomic<uint32_t> goSlice{0};
    std::atomic<int> sleepers{0};
    std::atomic<bool> helperStop{false};
    std::mutex helperMutex;
    std::condition_variable helperCond;

    // Turns that don't all end together, for four players on three threads (see gba_link.cpp): what each player's port
    // did by the end of each turn, the transfers handed out to each and not yet started on it, and how far each has got
    static const int RING = 8;
    struct Record {
        bool start = false, awake = false, active = false;
        uint8_t mode = 0;
        uint16_t send = 0xFFFF, sioCnt = 0;
        uint32_t data32 = 0;
        uint64_t startAt = 0;
    };
    struct Delivery {
        uint64_t finishAt;
        uint16_t data[4];
        bool child;
    };
    std::atomic<bool> pipelined{false};
    int slack = 0;
    Record records[MAX_PLAYERS][RING];
    std::vector<Delivery> deliveries[MAX_PLAYERS];
    std::atomic<uint32_t> turnsDone[MAX_PLAYERS] = {};
    std::atomic<bool> claimed[MAX_PLAYERS] = {};
    std::atomic<uint32_t> decided{0};
    std::atomic<bool> working{false};
    std::atomic<int> runningTurns{0};
    std::mutex decideMutex;

    int pipelineSlack() const;
    void enterPipeline();
    bool takeTurn(int worker);
    void playTurn(int player, uint32_t turn);
    void tryDecide();
    void decide(uint32_t turn);
    void deliver(int player, uint64_t position);
    void quiesce();

    void runPlayers(int from, int to);
    void helperLoop(int index);
    void startHelpers(int count);
    void stopHelpers();
    void snapshot();
    void sync();
    void startMulti();
    void startNormal(int master);
};
