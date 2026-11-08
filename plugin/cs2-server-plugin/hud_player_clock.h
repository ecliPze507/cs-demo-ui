#pragma once

#include <cstdint>

// The spectated player's own clock. With TrueView (cl_demo_predict) the game draws that player from their user
// commands, a few ticks past the server's snapshot on screen: 1 to 3 ticks on LAN, up to 7 on matchmaking. That tick
// is the newest their simulation time has reached, kept from frame to frame, and at least the tick on screen. On 84 to
// 91% of moving frames it is the tick of the predicted position; on the rest one past it, where TrueView drew a tick
// behind for a frame (docs/validation.md, finding 55). Pure, for the unit tests.

// A lead longer than this isn't TrueView's: the first frames of a seek.
constexpr int kHudPlayerClockMaxLead = 32;
// TrueView runs the player ahead on every tick on screen. Without it, their own time was past the tick on screen on 7
// of 1.26 million ticks in 250 runs, never two in a row (finding 55): it takes this many in a row.
constexpr int kHudRunAheadTicks = 4;

class HudPlayerClock {
   public:
    // One frame: the spectated player (HudPlayerKey) and pawn, the tick on screen (-1 unknown) and their own
    // simulation time's tick (-1 unknown). A new player or pawn, a death or a skip starts over. Returns Tick().
    int Update(uint64_t player, int pawnIndex, bool isAlive, bool isSkipping, int shownTick, int simulationTick);
    // The player's tick, numbered as the tick on screen; -1 unknown.
    int Tick() const { return tick_; }
    // How far it is past the tick on screen: 0 without TrueView.
    int Lead() const { return lead_; }
    // TrueView has run a player ahead since the last Reset: on kHudRunAheadTicks ticks on screen in a row.
    bool HasRunAhead() const { return hasRunAhead_; }
    // A new demo.
    void Reset();

   private:
    uint64_t player_ = 0;
    int pawnIndex_ = 0;
    int newest_ = -1;
    int tick_ = -1;
    int lead_ = 0;
    int aheadShown_ = -1;  // the last tick on screen with a lead
    int aheadTicks_ = 0;   // the ticks on screen with a lead in a row up to it
    bool hasRunAhead_ = false;
};
