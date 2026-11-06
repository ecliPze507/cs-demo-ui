#pragma once

#include <cstdint>

#include "hud_game_shot.h"
#include "hud_weapon_types.h"

// The burst rule (measurement spec 13): a shot starts a new burst once the gun has recovered from the shot before it,
// by CS2's own recovery, so a burst's first shot is a fresh one. Pure, so the unit tests use it.
//
// CS2's recovery, checked against the demos' m_fAccuracyPenalty on the 15 corpus demos (docs/validation.md,
// finding 39):
//   - After a shot the firing inaccuracy falls towards the stance's: by a factor of 10 every recovery time (median
//     exactly 1.0000 of the weapon data's on 631,728 decaying ticks).
//   - The recovery time is the gun's standing or crouched one (the tick's own FL_DUCKING), moved linearly to its
//     final one as the recoil index, rounded down, goes from the transition's start bullet to its end bullet. The
//     index is the tick before's: 99.9% of ticks to 0.5% on the guns that move (the unrounded index, 49 to 89%).
//   - The recoil index goes up by 1 a shot. Once the gun could fire again, a tick after its cycle, it falls to a
//     hundredth every second (exactly 2 ln 10 a second, on 26 guns). Worked out from the shots, it agreed with the
//     demo's own on 99.94% of 38,197 shots' burst calls.
// Recovered: what the shot before added is down to a tenth, so the ticks since, each counted as a share of its
// recovery time, add up to one. Of the bursts the fixed 250 ms before this started after a shot of the same gun, 21%
// came before the gun had recovered.
//
// In the air the game holds the penalty at the jump's and adds the landing's on landing (finding 34): the clock
// counts air ticks as ground ones, as firing recovery only.

// The recovery time on a tick: standing or crouched, the final one late in a spray (recoilIndexFloor: the index of the
// tick before, rounded down).
float HudRecoveryTimeFor(const HudWeaponRecovery& recovery, bool isCrouched, int recoilIndexFloor);

// The longest the gun can take to recover, in ticks: how far back a shot before can make a shot a burst's second.
// The fallback rule's for an unknown gun.
int HudRecoveryWindowTicks(const HudWeaponSpeed* weapon, float tickInterval);

// Without the gun's data (not in the table): shots less than 250 ms apart are one burst, the HUD's rule before.
constexpr int kHudFallbackBurstGapTicks = 16;

// The stance of this many ticks back is kept: more than the slowest recovery takes (the R8's 0.9 s, 58 ticks), and
// more than Rule F looks back for events (kHudFreshEventWindowTicks and the tick before it). An older tick counts as
// standing.
constexpr int kHudRecoveryStanceTicks = 512;

enum class HudBurstStart : uint8_t {
    Unknown,    // the first shot the clock saw: one before it may have gone unseen
    Starts,     // the gun had recovered from the shot before (or it was another gun's)
    Continues,  // it hadn't
};

// A player's state on one tick, for the burst rule (the stance) and Rule F's events (hud_game_shot.h): landing (on the
// ground, not on the tick before), drew (the gun held, not on the tick before) and a mode change (scoped in or out).
struct HudTickState {
    int8_t isCrouched = -1;     // FL_DUCKING: 1, 0, -1 unknown (counted as standing)
    int8_t isOnGround = -1;     // 1, 0, -1 unknown
    uint16_t heldItemDef = 0;   // the active weapon's item definition index (the table's), 0 none
    int8_t heldModeIndex = -1;  // its mode index (HudGameModeIndex); -1: the weapon held isn't known
};

// Rule F's answer for a shot (HudRecoveryClock::Shot): its penalty is fresh, and the latest event still pending.
struct HudFreshPenalty {
    bool isTested = false;  // a burst's candidate with a known penalty and gun
    bool isFresh = false;
    HudFreshCause cause = HudFreshCause::None;
    int ticks = -1;          // shot tick less the event's
    double excess = 0.0;     // X: the penalty above the gun's base
    double reference = 0.0;  // what the shot before added (E_ref)
};

// A burst's first shot (start not Continues) accurate by Rule V and fresh (Rule F) is RECOVERING.
HudShotVerdict HudFreshVerdict(HudShotVerdict verdict, HudBurstStart start, const HudFreshPenalty& fresh);

// One player's gun recovery, tick by tick, for the burst rule.
class HudRecoveryClock {
   public:
    // The player's stance on this tick: 1 crouched (the pawn's FL_DUCKING), 0 not, -1 unknown (counted as standing).
    // Once per tick shown; the same tick again replaces it. Ticks never noted count as standing.
    void Note(int tick, int isCrouched) {
        HudTickState state;
        state.isCrouched = (int8_t)isCrouched;
        Note(tick, state);
    }
    // The same, with what Rule F's events need.
    void Note(int tick, const HudTickState& state);
    // shots fired on tick by this gun (weapon: its row, NULL unknown; weaponMode 0 or 1 picks its cycle). Whether they
    // start a burst. A tick at or before the last shot's (fast playback: shots placed after the newest) continues it.
    // game: the shot's Rule V answer (hud_game_shot.h), for Rule F: fresh gets its answer, worked out against the
    // shot before and the ticks since, and what the shot added (HudShotAdded) is kept for the next one's. Rule F's
    // events on the shot's own tick see the shot's gun in its mode (game->modeIndex): a sniper drops its scope on the
    // tick it fires.
    HudBurstStart Shot(int tick, const HudWeaponSpeed* weapon, int weaponMode, int shots, float tickInterval,
                       const HudShotGame* game = nullptr, HudFreshPenalty* fresh = nullptr);
    // A seek or a new player: the shots before are forgotten.
    void Clear() { *this = HudRecoveryClock(); }

   private:
    struct Kept {
        int tick;
        HudTickState state;
    };
    Kept ticks_[kHudRecoveryStanceTicks] = {};
    bool hasStance_ = false;
    bool hasShot_ = false;
    int lastShotTick_ = 0;
    const HudWeaponSpeed* weapon_ = nullptr;
    int weaponMode_ = 0;
    float recoilIndex_ = 0.f;  // right after the last shot
    // What the last shot left above its gun's floor (HudShotAdded: its P and mode), for Rule F's reference.
    bool hasLastAdded_ = false;
    double lastAdded_ = 0.0;
    int StanceAt(int tick) const;
    const HudTickState* StateAt(int tick) const;
    HudFreshPenalty Fresh(int tick, const HudWeaponSpeed* weapon, const HudShotGame& game, float tickInterval) const;
};
