#include "hud_player_clock.h"

int HudPlayerClock::Update(uint64_t player, int pawnIndex, bool isAlive, bool isSkipping, int shownTick,
                           int simulationTick) {
    bool isBreak = player != player_ || pawnIndex != pawnIndex_ || !isAlive || isSkipping || shownTick < 0;
    if (newest_ != -1 && newest_ - shownTick > kHudPlayerClockMaxLead) {
        isBreak = true;
    }
    player_ = player;
    pawnIndex_ = pawnIndex;
    if (isBreak) {
        newest_ = -1;
        aheadShown_ = -1;
        aheadTicks_ = 0;
    }
    if (!isAlive || isSkipping || shownTick < 0) {
        tick_ = shownTick;
        lead_ = 0;
        return tick_;
    }
    if (simulationTick > newest_ && simulationTick - shownTick <= kHudPlayerClockMaxLead) {
        newest_ = simulationTick;
    }
    tick_ = newest_ > shownTick ? newest_ : shownTick;
    lead_ = tick_ - shownTick;
    if (lead_ == 0) {
        aheadShown_ = -1;
        aheadTicks_ = 0;
    } else if (shownTick != aheadShown_) {
        bool isInRow = aheadShown_ != -1 && shownTick > aheadShown_ && shownTick - aheadShown_ <= 4;
        aheadTicks_ = isInRow ? aheadTicks_ + 1 : 1;
        aheadShown_ = shownTick;
        if (aheadTicks_ >= kHudRunAheadTicks) {
            hasRunAhead_ = true;
        }
    }
    return tick_;
}

void HudPlayerClock::Reset() { *this = HudPlayerClock(); }
