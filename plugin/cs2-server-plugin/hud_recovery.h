#pragma once

#include <cstdint>

#include "hud_game_shot.h"
#include "hud_ticks.h"
#include "hud_weapon_types.h"

float HudRecoveryTimeFor(const HudWeaponRecovery& recovery, bool isCrouched, int recoilIndexFloor);

int HudRecoveryWindowTicks(const HudWeaponSpeed* weapon, float tickInterval);

constexpr int kHudFallbackBurstGapTicks = 16;

constexpr int kHudRecoveryStanceTicks = 8 * kHudMaxTickRate;
static_assert(kHudRecoveryStanceTicks > kHudFreshEventWindowTicks * kHudMaxTickRate / 64 + 1);

enum class HudBurstStart : uint8_t {
    Unknown,
    Starts,
    Continues,
};

struct HudTickState {
    int8_t isCrouched = -1;
    int8_t isOnGround = -1;
    uint16_t heldItemDef = 0;
    int8_t heldModeIndex = -1;
};

struct HudFreshPenalty {
    bool isTested = false;
    bool isFresh = false;
    bool isUnknown = false;
    HudFreshCause cause = HudFreshCause::None;
    int ticks = -1;
    double excess = 0.0;
    double reference = 0.0;
};

HudShotVerdict HudFreshVerdict(HudShotVerdict verdict, HudBurstStart start, const HudFreshPenalty& fresh);

class HudRecoveryClock {
   public:
    void Note(int tick, const HudTickState& state);
    HudBurstStart Shot(int tick, const HudWeaponSpeed* weapon, int weaponMode, int shots, float tickInterval,
                       const HudShotGame* game = nullptr, HudFreshPenalty* fresh = nullptr);
    void Clear() {
        int snapshotTicks = snapshotTicks_;
        *this = HudRecoveryClock();
        snapshotTicks_ = snapshotTicks;
    }
    void SetSnapshotTicks(int ticks) { snapshotTicks_ = ticks < 1 ? 1 : ticks; }
    int SnapshotTicks() const { return snapshotTicks_; }

   private:
    struct Kept {
        int tick = INT32_MIN;
        HudTickState state;
    };
    Kept ticks_[kHudRecoveryStanceTicks] = {};
    bool hasStance_ = false;
    bool hasShot_ = false;
    int lastShotTick_ = 0;
    const HudWeaponSpeed* weapon_ = nullptr;
    int weaponMode_ = 0;
    float recoilIndex_ = 0.f;
    bool hasLastAdded_ = false;
    double lastAdded_ = 0.0;
    int snapshotTicks_ = 1;
    int StanceAt(int tick) const;
    const HudTickState* StateAt(int tick) const;
    HudFreshPenalty Fresh(int tick, const HudWeaponSpeed* weapon, const HudShotGame& game, float tickInterval) const;
};
