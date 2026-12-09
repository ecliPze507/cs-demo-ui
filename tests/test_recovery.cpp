#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <cstring>

#include "hud_history_file.h"
#include "hud_recovery.h"
#include "hud_shot_index.h"
#include "hud_shots.h"
#include "hud_tally.h"
#include "hud_weapon.h"
#include "hud_weapon_speeds.generated.h"

namespace {

const HudWeapon kFrozenAk = {
    7,           "weapon_ak47", 215.f, 215.f, HudWeaponCategory::Rifle, {0.368f, 0.506f, 0.305257f, 0.419728f, 2, 5},
    {0.1f, 0.1f}};
const HudWeapon kFrozenDeagle = {1,
                                 "weapon_deagle",
                                 230.f,
                                 230.f,
                                 HudWeaponCategory::Pistol,
                                 {0.8112f, 0.8112f, 0.449927f, 0.449927f, 3, 10},
                                 {0.225f, 0.225f}};
const HudWeapon kFrozenNegev = {28,
                                "weapon_negev",
                                150.f,
                                150.f,
                                HudWeaponCategory::MachineGun,
                                {0.3f, 0.1f, 0.25f, 0.08f, 9, 12},
                                {0.075f, 0.075f}};
constexpr float kTick = 1.f / 64.f;

void Stance(HudRecoveryClock& clock, int from, int to, int isCrouched) {
    HudTickState state;
    state.isCrouched = (int8_t)isCrouched;
    for (int tick = from; tick <= to; tick++) {
        clock.Note(tick, state);
    }
}

}  // namespace

TEST_CASE("A tick's shots: the gun of the tick before, this tick's stance and held weapon") {
    HudRecoveryInput before = {7, 0, 0, 7, 0};
    HudRecoveryInput tick = {9, 1, 1, 9, 1};
    HudRecoveryInput shot = HudShotRecovery(&before, tick);
    CHECK(shot.itemDef == 7);
    CHECK(shot.weaponMode == 0);
    CHECK(shot.isCrouched == 1);
    CHECK(shot.heldItemDef == 9);
    CHECK(shot.heldModeIndex == 1);
    HudRecoveryInput none;
    CHECK(HudShotRecovery(&none, tick).itemDef == 9);
    CHECK(HudShotRecovery(nullptr, tick).itemDef == 9);
}

TEST_CASE("Recovery time: standing, crouched, and the final one late in a spray") {
    CHECK(HudRecoveryTimeFor(kFrozenAk.recovery, false, 0) == doctest::Approx(0.368f));
    CHECK(HudRecoveryTimeFor(kFrozenAk.recovery, false, 2) == doctest::Approx(0.368f));
    CHECK(HudRecoveryTimeFor(kFrozenAk.recovery, false, 3) == doctest::Approx(0.414f));
    CHECK(HudRecoveryTimeFor(kFrozenAk.recovery, false, 5) == doctest::Approx(0.506f));
    CHECK(HudRecoveryTimeFor(kFrozenAk.recovery, false, 30) == doctest::Approx(0.506f));
    CHECK(HudRecoveryTimeFor(kFrozenAk.recovery, true, 10) == doctest::Approx(0.419728f));
    CHECK(HudRecoveryTimeFor(kFrozenNegev.recovery, false, 12) == doctest::Approx(0.1f));
    CHECK(HudRecoveryTimeFor(kFrozenNegev.recovery, true, 10) == doctest::Approx(0.193333f));
    HudWeaponRecovery step = {1.f, 2.f, 1.f, 2.f, 3, 3};
    CHECK(HudRecoveryTimeFor(step, false, 2) == doctest::Approx(1.f));
    CHECK(HudRecoveryTimeFor(step, false, 3) == doctest::Approx(2.f));
}

TEST_CASE("Recovery window: the longest the gun can take, in ticks") {
    CHECK(HudRecoveryWindowTicks(&kFrozenAk, kTick) == 33);
    CHECK(HudRecoveryWindowTicks(&kFrozenDeagle, kTick) == 52);
    CHECK(HudRecoveryWindowTicks(nullptr, kTick) == kHudFallbackBurstGapTicks);
}

TEST_CASE("Recovery clock: the stance kept outlasts every gun's longest recovery") {
    for (const HudWeapon& weapon : kHudWeaponSpeeds) {
        if (HudWeaponShowsThreshold(weapon.category)) {
            CAPTURE(weapon.className);
            CHECK(HudRecoveryWindowTicks(&weapon, kTick) < kHudRecoveryStanceTicks);
        }
    }
}

TEST_CASE("Recovery clock: a tap recovers in the gun's recovery time") {
    HudRecoveryClock ak;
    Stance(ak, 90, 200, 0);
    CHECK(ak.Shot(100, &kFrozenAk, 0, 1, kTick) == HudBurstStart::Unknown);
    CHECK(ak.Shot(123, &kFrozenAk, 0, 1, kTick) == HudBurstStart::Continues);
    CHECK(ak.Shot(147, &kFrozenAk, 0, 1, kTick) == HudBurstStart::Starts);

    HudRecoveryClock deagle;
    Stance(deagle, 0, 200, 0);
    deagle.Shot(10, &kFrozenDeagle, 0, 1, kTick);
    CHECK(deagle.Shot(61, &kFrozenDeagle, 0, 1, kTick) == HudBurstStart::Continues);
    CHECK(deagle.Shot(113, &kFrozenDeagle, 0, 1, kTick) == HudBurstStart::Starts);
}

TEST_CASE("Recovery clock: air ticks count as ground ones") {
    HudTickState ground;
    ground.isCrouched = 0;
    ground.isOnGround = 1;
    HudTickState air = ground;
    air.isOnGround = 0;
    HudRecoveryClock jumped;
    for (int tick = 90; tick <= 200; tick++) {
        jumped.Note(tick, tick > 100 && tick < 140 ? air : ground);
    }
    CHECK(jumped.Shot(100, &kFrozenAk, 0, 1, kTick) == HudBurstStart::Unknown);
    CHECK(jumped.Shot(123, &kFrozenAk, 0, 1, kTick) == HudBurstStart::Continues);
    CHECK(jumped.Shot(147, &kFrozenAk, 0, 1, kTick) == HudBurstStart::Starts);
}

TEST_CASE("Recovery clock: crouched recovers faster; an unknown stance counts as standing") {
    HudRecoveryClock crouched;
    Stance(crouched, 0, 100, 1);
    crouched.Shot(10, &kFrozenAk, 0, 1, kTick);
    CHECK(crouched.Shot(29, &kFrozenAk, 0, 1, kTick) == HudBurstStart::Continues);
    CHECK(crouched.Shot(49, &kFrozenAk, 0, 1, kTick) == HudBurstStart::Starts);

    HudRecoveryClock unknown;
    unknown.Shot(10, &kFrozenAk, 0, 1, kTick);
    CHECK(unknown.Shot(30, &kFrozenAk, 0, 1, kTick) == HudBurstStart::Continues);
    CHECK(unknown.Shot(54, &kFrozenAk, 0, 1, kTick) == HudBurstStart::Starts);
}

TEST_CASE("Recovery clock: after a spray the gun takes its final time until the recoil index falls") {
    HudRecoveryClock ak;
    Stance(ak, 290, 500, 0);
    const int spray[] = {300, 306, 313, 319, 326, 332, 338, 345, 351, 358};
    for (int tick : spray) {
        HudBurstStart start = ak.Shot(tick, &kFrozenAk, 0, 1, kTick);
        CHECK(start == (tick == 300 ? HudBurstStart::Unknown : HudBurstStart::Continues));
    }
    HudRecoveryClock early = ak;
    CHECK(early.Shot(358 + 29, &kFrozenAk, 0, 1, kTick) == HudBurstStart::Continues);
    CHECK(ak.Shot(358 + 30, &kFrozenAk, 0, 1, kTick) == HudBurstStart::Starts);

    HudRecoveryClock negev;
    Stance(negev, 690, 900, 0);
    int last = 0;
    for (int i = 0; i < 20; i++) {
        last = 700 + (int)(i * 4.8 + 0.5);
        negev.Shot(last, &kFrozenNegev, 0, 1, kTick);
    }
    HudRecoveryClock standing = negev;
    CHECK(standing.Shot(last + 6, &kFrozenNegev, 0, 1, kTick) == HudBurstStart::Continues);
    standing = negev;
    CHECK(standing.Shot(last + 7, &kFrozenNegev, 0, 1, kTick) == HudBurstStart::Starts);
    HudRecoveryClock ducked = negev;
    Stance(ducked, last + 1, last + 10, 1);
    CHECK(ducked.Shot(last + 6, &kFrozenNegev, 0, 1, kTick) == HudBurstStart::Starts);
}

TEST_CASE("Recovery clock: another gun starts a burst, an earlier tick continues, no data falls back to 250 ms") {
    HudRecoveryClock clock;
    clock.Shot(100, &kFrozenAk, 0, 1, kTick);
    CHECK(clock.Shot(105, &kFrozenDeagle, 0, 1, kTick) == HudBurstStart::Starts);
    CHECK(clock.Shot(103, &kFrozenDeagle, 0, 1, kTick) == HudBurstStart::Continues);
    CHECK(clock.Shot(105, &kFrozenDeagle, 0, 1, kTick) == HudBurstStart::Continues);

    HudRecoveryClock unknown;
    CHECK(unknown.Shot(10, nullptr, 0, 1, kTick) == HudBurstStart::Unknown);
    CHECK(unknown.Shot(26, nullptr, 0, 1, kTick) == HudBurstStart::Continues);
    CHECK(unknown.Shot(43, nullptr, 0, 1, kTick) == HudBurstStart::Starts);
    unknown.Clear();
    CHECK(unknown.Shot(50, nullptr, 0, 1, kTick) == HudBurstStart::Unknown);
}

TEST_CASE("Tracker: bursts by the gun's recovery") {
    HudShotTracker tracker;
    HudRecoveryInput ak;
    ak.itemDef = 7;
    ak.isCrouched = 0;
    for (int tick = 1; tick <= 100; tick++) {
        int shots = tick == 10 || tick == 30 || tick == 54 ? 1 : 0;
        tracker.Update(tick, 0.f, 73.1f, true, 1, shots, {true, 73.1f}, false, ak);
        if (tick == 30) {
            CHECK(tracker.LastShotStart() == HudBurstStart::Continues);
        }
    }
    CHECK(tracker.LastShotStart() == HudBurstStart::Starts);
    CHECK(tracker.LatestBurst().tick == 54);
    CHECK(tracker.LatestBurst().burstShots == 1);
    REQUIRE(tracker.BurstAt(30) != nullptr);
    CHECK(tracker.BurstAt(30)->tick == 10);
    CHECK(tracker.BurstAt(30)->burstShots == 2);

    HudShotTracker placed;
    placed.Update(1, 0.f, 73.1f, true, 1, 1, {true, 73.1f}, false, ak);
    for (int tick = 2; tick <= 30; tick++) {
        placed.Update(tick, 0.f, 73.1f, true, 1, 0, {true, 73.1f}, false, ak);
    }
    placed.AddShot(21, 0.f, 73.1f, HudShotVerdict::Accurate, 1, true, 7, 0);
    CHECK(placed.LastShotStart() == HudBurstStart::Continues);
    CHECK(placed.LatestBurst().burstShots == 2);
}

TEST_CASE("Tally: bursts by each shot's own start; an unknown one falls back to the gun's window") {
    HudFirstShotTally tally;
    for (int tick = 0; tick <= 300; tick++) {
        tally.Watch(tick, 1);
    }
    const auto accurate = HudShotVerdict::Accurate;
    tally.Record(1, 100, 1, accurate, false, HudBurstStart::Unknown, 33);
    tally.Record(1, 120, 1, accurate, false, HudBurstStart::Continues, 33);
    tally.Record(1, 150, 1, accurate, false, HudBurstStart::Starts, 33);
    tally.Record(1, 160, 1, accurate, false, HudBurstStart::Unknown, 33);
    tally.Record(1, 200, 1, accurate, false, HudBurstStart::Unknown, 33);
    CHECK(tally.Count(1, 300, 1, false).demoTotal == 3);
    CHECK(tally.Record(1, 160, 1, accurate, false, HudBurstStart::Starts, 33) == HudTallyResult::Duplicate);
    CHECK(tally.Count(1, 300, 1, false).demoTotal == 4);

    tally.Break();
    for (int tick = 1000; tick <= 1100; tick++) {
        tally.Watch(tick, 2);
    }
    tally.Record(1, 1010, 2, accurate, false, HudBurstStart::Starts, 33);
    tally.Record(1, 1050, 2, accurate, false, HudBurstStart::Starts, 33);
    HudFirstShotCounts counts = tally.Count(1, 1100, 2, false);
    CHECK(counts.roundTotal == 1);
}

TEST_CASE("History record: the stance from version 4 on") {
    uint8_t bytes[kHudHistoryRecordSize] = {};
    bytes[20] = 1 | 2;
    bytes[21] = (uint8_t)(2u << 6);
    CHECK(HudDecodeHistoryRecord(bytes, 4).isCrouched == 1);
    CHECK(HudDecodeHistoryRecord(bytes, 3).isCrouched == -1);
    bytes[21] = (uint8_t)(1u << 6);
    CHECK(HudDecodeHistoryRecord(bytes, 4).isCrouched == 0);
    bytes[21] = 0;
    CHECK(HudDecodeHistoryRecord(bytes, 4).isCrouched == -1);
}

TEST_CASE("History record: the velocity modifier from version 8 on, when read") {
    uint8_t bytes[kHudHistoryRecordSize] = {};
    bytes[20] = 1 | 2 | 128;
    float modifier = 0.218235f;
    memcpy(bytes + 24, &modifier, 4);
    CHECK(HudDecodeHistoryRecord(bytes, 8).modifier == modifier);
    CHECK(HudDecodeHistoryRecord(bytes, 7).modifier == -1.f);
    bytes[20] = 1 | 2;
    CHECK(HudDecodeHistoryRecord(bytes, 8).modifier == -1.f);
    bytes[20] = 1 | 2 | 128;
    modifier = std::nanf("");
    memcpy(bytes + 24, &modifier, 4);
    CHECK(HudDecodeHistoryRecord(bytes, 8).modifier == -1.f);
}

TEST_CASE("Shot index: a shot on the tick the player switches away is the gun's, not a new burst") {
    HudBurstIndexer indexer;
    for (int tick = 0; tick < 80; tick++) {
        HudFileRecord r;
        r.isPresent = true;
        r.isAlive = true;
        r.hasVelocity = true;
        r.hasButtons = true;
        r.pawnIndex = 104;
        r.isOnGround = 1;
        r.isScoped = 0;
        r.weaponMode = 0;
        r.isCrouched = 0;
        r.itemDef = tick < 22 ? 7 : 43;
        r.shots = tick == 10 || tick == 16 || tick == 22 ? 1 : 0;
        indexer.Add(r, tick);
    }
    REQUIRE(indexer.Bursts().size() == 1);
    CHECK(indexer.Bursts()[0].tick == 10);
    CHECK(indexer.Bursts()[0].burstShots == 3);
}
