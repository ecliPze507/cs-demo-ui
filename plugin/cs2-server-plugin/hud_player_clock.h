#pragma once

#include <cstdint>

// TrueView (cl_demo_predict) draws the spectated player from their user commands, ahead of the snapshot on screen
// (finding 55).

constexpr int kHudPlayerClockMaxLead = 32;
// Without TrueView a lead never comes twice in a row (finding 55).
constexpr int kHudRunAheadTicks = 4;

class HudPlayerClock {
   public:
    int Update(uint64_t player, int pawnIndex, bool isAlive, bool isSkipping, int shownTick, int simulationTick);
    int Tick() const { return tick_; }
    int Lead() const { return lead_; }
    bool HasRunAhead() const { return hasRunAhead_; }
    void Reset();

   private:
    uint64_t player_ = 0;
    int pawnIndex_ = 0;
    int newest_ = -1;
    int tick_ = -1;
    int lead_ = 0;
    int aheadShown_ = -1;
    int aheadTicks_ = 0;
    bool hasRunAhead_ = false;
};
