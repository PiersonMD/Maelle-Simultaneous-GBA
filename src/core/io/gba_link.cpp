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

#include <algorithm>
#include <chrono>

#include "../core.h"
#include "../worker_thread.h"

// The link cable runs every player in turns of one scanline (QUANTUM cycles): each core runs until its LINK_SYNC task
// stops it at the end of its turn, so all of them are always at the same point of their own emulated time when the
// turn ends. With two players both run on the calling thread; with three or four, helper threads on other CPU cores can
// run the last ones at the same time, and the calling thread waits for them before the turn ends. A turn can also be a
// few scanlines (turnLines), so the threads wait for each other less often. Nothing a core reads during its turn comes
// from another core as it runs: what the other ports show (SD, and SI in Normal mode) is a snapshot taken at the end of
// the last turn, so every player sees the same thing whichever thread runs it. That point is where transfers are handed
// out: a transfer started during a turn is delivered to every player at the end of it, finishing for all of them at the
// same later moment, when the cycles the transfer takes have passed since it started. The data each player sends is
// what it had written when the turn ended; games write it before the parent starts a transfer, as they must on hardware
// too, since the parent can start at any time. A turn is shorter than any Multi-Player transfer, so those finish
// exactly on time; Normal transfers at 256KHz or 2MHz can take less than a turn, and finish up to a turn late, which
// games waiting on the interrupt or the start bit don't notice. However the players are spread over threads, what each
// sees depends only on the turns, so the cable behaves the same every time.
//
// Four players on three threads can't be split evenly that way: the thread with two players would hold up the others
// every turn. Instead, players 1, 3 and 4 each stay on one thread, and player 2 is taken by whichever thread is free,
// with players allowed to be a turn or so apart ("slack"). Each player keeps a record of what its port did by the end
// of each turn; once every player has finished a turn, its transfers are worked out from the records, and each player
// starts the ones handed to it at the beginning of its next turn, on its own thread, timed from where it is then. The
// slack is kept small enough that this is always before the transfer finishes (the turns plus the slack are shorter
// than a Multi-Player transfer), so transfers still finish at the same moment for everyone.
//
// Multi-Player mode (GBATEK, "SIO Multi-Player Mode"): only the parent (player 0) starts transfers; each player sends
// SIOMLT_SEND and everyone receives all four values in SIOMULTI0-3, FFFFh for players that aren't there or aren't in
// Multi-Player mode, with the serial interrupt on each GBA that enables it. Normal mode is between two players: the
// one on the internal clock shifts its SIODATA8 or SIODATA32 out and its partner's in, when the partner is on the
// external clock with its start bit set; otherwise the master shifts in ones from the idle line.

// Cycles a Multi-Player transfer takes at each baud rate for 2-4 players, as mGBA times them on hardware
static const uint32_t multiCycles[4][3] = {
    { 63427, 94884, 125829 },
    { 16241, 24104, 31457 },
    { 10998, 16241, 20972 },
    { 5755, 8376, 10486 }
};

bool GbaLink::connect(Core *core) {
    // The cable only reaches cores already in GBA mode, whose scheduler can then be given the turn's end
    if (playerCount >= MAX_PLAYERS || !core->gbaMode) return false;
    int id = playerCount++;
    players[id] = core;
    core->gbaSerial.link = this;
    core->gbaSerial.linkId = id;
    core->gbaSerial.linkStart = core->gbaSerial.linkIncoming = false;
    core->linkPaused = false;

    // A Multi-Player start made with nothing plugged in stays busy for good, which would keep the parent from starting
    // another, so plugging in ends it, as if it had finished with no one there
    core->gbaSerial.multiActive = false;

    // A core plugged in before keeps its turn's end; LINK_SYNC drops itself while a core isn't connected
    bool queued = false;
    for (size_t i = 0; i < core->events.size(); i++)
        if (core->events[i].task == LINK_SYNC) queued = true;
    if (!queued) core->schedule(LINK_SYNC, quantum());
    snapshot();
    return true;
}

void GbaLink::disconnectAll() {
    // Unplug every core, whose ports then act as with nothing connected; a transfer under way ends without data
    stopHelpers();
    pipelined.store(false);
    for (auto &list : deliveries) list.clear();
    for (int i = 0; i < playerCount; i++) {
        GbaSerial &serial = players[i]->gbaSerial;
        serial.link = nullptr;
        serial.linkId = 0;
        serial.linkStart = serial.linkIncoming = false;
        players[i] = nullptr;
    }
    playerCount = 0;
    quanta = 0;
}

void GbaLink::runPlayers(int from, int to) {
    // Run players from to to - 1 until the end of their turns; a core in sleep mode doesn't advance, so it only runs a
    // frame of sleep each frame's worth of turns, which is as often as it would alone
    for (int i = from; i < to; i++) {
        Core *core = players[i];
        if (core->asleep()) {
            if (quanta % quantaPerFrame() == 0) core->runCore();
            continue;
        }
        core->linkPaused = false;
        while (!core->linkPaused && !core->asleep())
            core->runCore();
    }
}

void GbaLink::runQuantum() {
    // Run each player until the end of its turn, splitting three or four between this thread and the helpers: with two
    // threads this one keeps two of four or two of three, and with three it keeps two of four or one of three; four on
    // three threads run with slack instead
    int count = (playerCount > 2) ? std::max(1, std::min(threads, MAX_HELPERS + 1)) - 1 : 0;
    bool pipeline = count && playerCount % (count + 1) && pipelineSlack() > 0;
    if (pipelined.load() && (!pipeline || count != helperCount)) settle();
    if (count != helperCount) {
        if (count) startHelpers(count);
        else stopHelpers();
    }
    if (pipeline && !pipelined.load()) enterPipeline();

    if (pipelined.load()) {
        // Let the helpers take turns, and take turns here until player 1 has had one more
        working.store(true);
        if (sleepers.load()) {
            std::lock_guard<std::mutex> lock(helperMutex);
            helperCond.notify_all();
        }
        uint32_t target = turnsDone[0].load() + 1;
        SpinWait spin;
        while (turnsDone[0].load(std::memory_order_acquire) < target)
            if (!takeTurn(0)) spin.pause();
        return;
    }

    if (count) {
        int mine = (count == 1) ? playerCount - playerCount / 2 : playerCount - 2;
        for (int h = 0; h < count; h++) {
            helpers[h].from = mine + h * (playerCount - mine) / count;
            helpers[h].to = mine + (h + 1) * (playerCount - mine) / count;
        }
        uint32_t slice = goSlice.fetch_add(1) + 1;
        if (sleepers.load()) {
            std::lock_guard<std::mutex> lock(helperMutex);
            helperCond.notify_all();
        }
        runPlayers(0, mine);
        SpinWait spin;
        for (int h = 0; h < count; h++)
            while (helpers[h].done.load(std::memory_order_acquire) != slice)
                spin.pause();
    }
    else {
        runPlayers(0, playerCount);
    }
    quanta++;
    sync();
}

void GbaLink::startHelpers(int count) {
    // Start helpers on cores 2 and then 0, waiting from the turn before the next, taken before they exist, since they
    // can start running after it's been started
    stopHelpers();
    helperStop.store(false);
    helperFrom = goSlice.load();
    for (int h = 0; h < count; h++) {
        helpers[h].done.store(helperFrom);
        helpers[h].thread = new WorkerThread(h ? WorkerThread::CORE_0 : WorkerThread::CORE_2, &GbaLink::helperLoop,
            this, h);
    }
    helperCount = count;
}

void GbaLink::helperLoop(int index) {
    // Run the helper's players for each turn the calling thread starts, or with slack, take whatever turns this helper
    // can; between turns it spins, since they come quickly while the games run, and it sleeps once none has come for
    // 20 milliseconds, longer than a frame, or the games are paused. A wake-up from another core can take long enough to
    // hold a frame up, so the spin outlasts the wait for the display
    Helper &helper = helpers[index];
    uint32_t seen = helperFrom;
    bool wasPipelined = false;
    while (!helperStop.load()) {
        if (pipelined.load()) {
            wasPipelined = true;
            // Count this helper as taking a turn before checking it may, so quiesce can't miss one starting
            runningTurns.fetch_add(1);
            bool ran = working.load() && takeTurn(index + 1);
            runningTurns.fetch_sub(1);
            if (ran) continue;
            if (working.load()) {
                std::this_thread::yield();
                continue;
            }
            std::unique_lock<std::mutex> lock(helperMutex);
            sleepers.fetch_add(1);
            helperCond.wait(lock, [&] { return helperStop.load() || !pipelined.load() || working.load(); });
            sleepers.fetch_sub(1);
            continue;
        }

        // Back from slack, the next turn is the one after where settle left off
        if (wasPipelined) {
            seen = helperFrom;
            wasPipelined = false;
        }
        uint32_t slice;
        int spins = 0;
        auto idleSince = std::chrono::steady_clock::now();
        bool stop = false;
        while ((slice = goSlice.load(std::memory_order_acquire)) == seen) {
            if (helperStop.load() || pipelined.load()) {
                stop = true;
                break;
            }
            if ((++spins & 63) || std::chrono::steady_clock::now() - idleSince < std::chrono::milliseconds(20)) {
                std::this_thread::yield();
                continue;
            }
            std::unique_lock<std::mutex> lock(helperMutex);
            sleepers.fetch_add(1);
            helperCond.wait(lock, [&] { return goSlice.load() != seen || helperStop.load() || pipelined.load(); });
            sleepers.fetch_sub(1);
            spins = 0;
        }
        if (stop) continue;
        seen = slice;
        runPlayers(helper.from, helper.to);
        helper.done.store(slice, std::memory_order_release);
    }
}

void GbaLink::stopHelpers() {
    // End the helper threads between turns
    if (!helperCount) return;
    {
        std::lock_guard<std::mutex> lock(helperMutex);
        helperStop.store(true);
        helperCond.notify_all();
    }
    for (int h = 0; h < helperCount; h++) {
        helpers[h].thread->join();
        delete helpers[h].thread;
        helpers[h].thread = nullptr;
    }
    helperCount = 0;
}

int GbaLink::pipelineSlack() const {
    // How many turns players can be apart while a transfer handed out at the start of a player's turn is still before
    // it finishes: a transfer started in a turn is worked out once everyone has finished it, and a player that far
    // ahead starts it at most slack + 1 turns after that turn began, so that has to be shorter than the quickest
    // Multi-Player transfer with this many players
    if (playerCount < 2) return 0;
    uint32_t quickest = multiCycles[3][playerCount - 2];
    int turns = int((quickest - 1) / quantum()) - 1;
    return std::max(0, std::min(turns, RING - 1));
}

void GbaLink::enterPipeline() {
    // Start counting turns from where every player is now, all at the same point after a turn of their own
    slack = pipelineSlack();
    for (int i = 0; i < MAX_PLAYERS; i++) {
        turnsDone[i].store(0);
        claimed[i].store(false);
        deliveries[i].clear();
    }
    decided.store(0);
    working.store(false);
    pipelined.store(true);
}

bool GbaLink::takeTurn(int worker) {
    // Take the next turn of this thread's own player, or else of player 2, whichever is free and not too far ahead of
    // the last turn worked out; returns whether a turn was taken. Player 1 is this thread's, players 3 and 4 the
    // helpers', so their memory stays in their own CPU core's cache
    int own = worker ? worker + 1 : 0;
    for (int player : { own, 1 }) {
        if (player >= playerCount || claimed[player].load()) continue;
        uint32_t turn = turnsDone[player].load(std::memory_order_acquire);
        if (turn > decided.load(std::memory_order_acquire) + slack) continue;
        if (claimed[player].exchange(true, std::memory_order_acquire)) continue;

        // Only the thread holding a player moves its turns on, so they're settled now
        turn = turnsDone[player].load(std::memory_order_acquire);
        if (turn > decided.load(std::memory_order_acquire) + slack) {
            claimed[player].store(false, std::memory_order_release);
            continue;
        }
        playTurn(player, turn);
        turnsDone[player].store(turn + 1, std::memory_order_release);
        claimed[player].store(false, std::memory_order_release);
        tryDecide();
        return true;
    }
    return false;
}

void GbaLink::playTurn(int player, uint32_t turn) {
    // Start the transfers handed to the player, run its turn and keep what its port did
    Core *core = players[player];
    deliver(player, uint64_t(turn) * quantum());
    if (core->asleep()) {
        if (turn % quantaPerFrame() == 0) core->runCore();
    }
    else {
        core->linkPaused = false;
        while (!core->linkPaused && !core->asleep())
            core->runCore();
    }

    GbaSerial &serial = core->gbaSerial;
    Record &record = records[player][turn % RING];
    record.start = serial.linkStart;
    if (serial.linkStart) {
        // Where in the turns the transfer started: the turn ends where the next begins
        serial.linkStart = false;
        uint32_t elapsed = std::min(core->globalCycles - serial.linkStartCycles, quantum());
        record.startAt = uint64_t(turn + 1) * quantum() - elapsed;
    }
    record.mode = serial.mode();
    record.awake = !core->asleep();
    record.active = serial.active;
    record.send = serial.data8;
    record.sioCnt = serial.sioCnt;
    record.data32 = serial.data[0] | (uint32_t(serial.data[1]) << 16);
}

void GbaLink::tryDecide() {
    // Work out every turn all the players have finished
    std::lock_guard<std::mutex> lock(decideMutex);
    while (true) {
        uint32_t turn = decided.load();
        for (int i = 0; i < playerCount; i++)
            if (turnsDone[i].load(std::memory_order_acquire) <= turn) return;
        decide(turn);
        decided.store(turn + 1, std::memory_order_release);
    }
}

void GbaLink::decide(uint32_t turn) {
    // Hand out the transfers started in a turn from the players' records of it, like sync does from the ports
    Record *recs[MAX_PLAYERS];
    for (int i = 0; i < playerCount; i++) {
        recs[i] = &records[i][turn % RING];
        multiSeen[i].store(recs[i]->mode == GbaSerial::MULTI);
        soSeen[i].store((recs[i]->mode != GbaSerial::NORMAL8 && recs[i]->mode != GbaSerial::NORMAL32) ||
            recs[i]->active || (recs[i]->sioCnt & BIT(3)));
    }
    for (int m = 0; m < playerCount; m++) {
        Record &master = *recs[m];
        if (!master.start) continue;
        if (master.mode == GbaSerial::MULTI && m == 0) {
            Delivery out = { master.startAt + multiCycles[master.sioCnt & 3][playerCount - 2],
                { 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF }, false };
            for (int i = 0; i < playerCount; i++)
                if (recs[i]->mode == GbaSerial::MULTI && recs[i]->awake) out.data[i] = recs[i]->send;
            for (int i = 0; i < playerCount; i++) {
                if (recs[i]->mode != GbaSerial::MULTI || !recs[i]->awake) continue;
                out.child = (i > 0);
                deliveries[i].push_back(out);
            }
        }
        else if ((master.mode == GbaSerial::NORMAL8 || master.mode == GbaSerial::NORMAL32) && master.active) {
            bool wide = (master.mode == GbaSerial::NORMAL32);
            uint64_t finishAt = master.startAt + (wide ? 32 : 8) * ((master.sioCnt & BIT(1)) ? 8 : 64);
            uint32_t sent = wide ? master.data32 : (master.send & 0xFF), received = 0xFFFFFFFF;
            int other = partner(m);
            if (other >= 0) {
                Record &slave = *recs[other];
                if (slave.mode == master.mode && slave.active && !(slave.sioCnt & BIT(0)) && slave.awake) {
                    received = wide ? slave.data32 : (slave.send & 0xFF);
                    deliveries[other].push_back({ finishAt, { uint16_t(sent), uint16_t(sent >> 16) }, false });
                }
            }
            deliveries[m].push_back({ finishAt, { uint16_t(received), uint16_t(received >> 16) }, false });
        }
    }
}

void GbaLink::deliver(int player, uint64_t position) {
    // Start the transfers handed to a player, now at this point of the turns, to finish when they were due
    std::vector<Delivery> list;
    {
        std::lock_guard<std::mutex> lock(decideMutex);
        list.swap(deliveries[player]);
    }
    Core *core = players[player];
    GbaSerial &serial = core->gbaSerial;
    for (Delivery &delivery : list) {
        if (delivery.child) {
            serial.multiActive = true;
            for (int j = 0; j < 4; j++) serial.data[j] = 0xFFFF;
        }
        for (int j = 0; j < 4; j++) serial.linkData[j] = delivery.data[j];
        serial.linkIncoming = true;
        core->schedule(GBA_SERIAL_DONE, (delivery.finishAt > position) ? uint32_t(delivery.finishAt - position) : 1);
    }
}

void GbaLink::quiesce() {
    // Stop the helpers taking turns and wait for the ones they're taking
    working.store(false);
    SpinWait spin;
    while (runningTurns.load())
        spin.pause();
}

void GbaLink::settle() {
    // Bring every player up to the one furthest on, a turn at a time from the furthest behind, which can always go,
    // then work out the last turns and start what's handed out, and go back to turns that end together
    if (!pipelined.load()) return;
    quiesce();
    while (true) {
        int behind = 0;
        uint32_t most = 0;
        for (int i = 0; i < playerCount; i++) {
            most = std::max(most, turnsDone[i].load());
            if (turnsDone[i].load() < turnsDone[behind].load()) behind = i;
        }
        uint32_t turn = turnsDone[behind].load();
        if (turn == most) break;
        playTurn(behind, turn);
        turnsDone[behind].store(turn + 1);
        tryDecide();
    }
    tryDecide();
    uint64_t position = uint64_t(turnsDone[0].load()) * quantum();
    for (int i = 0; i < playerCount; i++)
        deliver(i, position);
    helperFrom = goSlice.load();
    pipelined.store(false);
}

void GbaLink::snapshot() {
    // Take what each port shows the others: whether it's in Multi-Player mode, and the level it drives SO to, which
    // is SIOCNT bit 3 while it's idle in Normal mode and high otherwise (data while transferring is taken as high)
    for (int i = 0; i < playerCount; i++) {
        const GbaSerial &serial = players[i]->gbaSerial;
        GbaSerial::Mode m = serial.mode();
        multiSeen[i].store(m == GbaSerial::MULTI);
        soSeen[i].store((m != GbaSerial::NORMAL8 && m != GbaSerial::NORMAL32) || serial.active ||
            (serial.sioCnt & BIT(3)));
    }
}

bool GbaLink::allMulti(int id) const {
    // SD reads high in Multi-Player mode once every GBA on the cable is in it; the asking player is, since it asks
    // from that mode, and the others are as of the end of the last turn
    for (int i = 0; i < playerCount; i++)
        if (i != id && !multiSeen[i].load(std::memory_order_relaxed)) return false;
    return playerCount > 1;
}

bool GbaLink::partnerSo(int id) const {
    // The level the Normal mode partner drives SO to as of the end of the last turn, high with nobody there
    int other = partner(id);
    return (other < 0) || soSeen[other].load(std::memory_order_relaxed);
}

int GbaLink::partner(int id) const {
    // Normal mode connects two GBAs, the first two players
    if (playerCount < 2 || id > 1) return -1;
    return id ^ 1;
}

void GbaLink::sync() {
    // Hand out the transfers started during the turn, while every core is stopped at the same moment
    for (int i = 0; i < playerCount; i++) {
        GbaSerial &serial = players[i]->gbaSerial;
        if (!serial.linkStart) continue;
        serial.linkStart = false;
        GbaSerial::Mode mode = serial.mode();
        if (mode == GbaSerial::MULTI && i == 0)
            startMulti();
        else if ((mode == GbaSerial::NORMAL8 || mode == GbaSerial::NORMAL32) && serial.active)
            startNormal(i);
    }
    snapshot();
}

void GbaLink::startMulti() {
    // Time the transfer from when the parent started it, and collect what each player sends
    Core *parent = players[0];
    GbaSerial &master = parent->gbaSerial;
    uint32_t duration = multiCycles[master.sioCnt & 3][(playerCount > 2) ? (playerCount - 2) : 0];
    uint32_t elapsed = parent->globalCycles - master.linkStartCycles;
    uint32_t delay = (elapsed < duration) ? (duration - elapsed) : 1;
    uint16_t values[4] = { 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF };
    for (int i = 0; i < playerCount; i++) {
        GbaSerial &serial = players[i]->gbaSerial;
        if (serial.mode() == GbaSerial::MULTI && !players[i]->asleep())
            values[i] = serial.data8;
    }

    // Every player in Multi-Player mode receives it at the same moment; children are busy until then
    for (int i = 0; i < playerCount; i++) {
        Core *core = players[i];
        GbaSerial &serial = core->gbaSerial;
        if (serial.mode() != GbaSerial::MULTI || core->asleep()) continue;
        if (i > 0) {
            serial.multiActive = true;
            for (int j = 0; j < 4; j++) serial.data[j] = 0xFFFF;
        }
        for (int j = 0; j < 4; j++) serial.linkData[j] = values[j];
        serial.linkIncoming = true;
        core->schedule(GBA_SERIAL_DONE, delay);
    }
}

void GbaLink::startNormal(int master) {
    // Time the transfer from when the master started it, at 8 or 64 cycles a bit
    Core *core = players[master];
    GbaSerial &serial = core->gbaSerial;
    bool wide = (serial.mode() == GbaSerial::NORMAL32);
    uint32_t duration = (wide ? 32 : 8) * ((serial.sioCnt & BIT(1)) ? 8 : 64);
    uint32_t elapsed = core->globalCycles - serial.linkStartCycles;
    uint32_t delay = (elapsed < duration) ? (duration - elapsed) : 1;
    uint32_t sent = wide ? (serial.data[0] | (uint32_t(serial.data[1]) << 16)) : (serial.data8 & 0xFF);

    // The partner takes part if it's waiting on the external clock in the same mode; otherwise the master reads ones
    uint32_t received = 0xFFFFFFFF;
    int other = partner(master);
    if (other >= 0) {
        Core *slaveCore = players[other];
        GbaSerial &slave = slaveCore->gbaSerial;
        if (slave.mode() == serial.mode() && slave.active && !(slave.sioCnt & BIT(0)) && !slaveCore->asleep()) {
            received = wide ? (slave.data[0] | (uint32_t(slave.data[1]) << 16)) : (slave.data8 & 0xFF);
            slave.linkData[0] = sent;
            slave.linkData[1] = sent >> 16;
            slave.linkIncoming = true;
            slaveCore->schedule(GBA_SERIAL_DONE, delay);
        }
    }
    serial.linkData[0] = received;
    serial.linkData[1] = received >> 16;
    serial.linkIncoming = true;
    core->schedule(GBA_SERIAL_DONE, delay);
}
