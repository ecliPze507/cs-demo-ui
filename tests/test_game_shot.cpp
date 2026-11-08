// The game's own record of each shot (hud_fire_bullets.h) and the rules that judge a shot by it (hud_game_shot.h):
// Rule V (the verdict), Rule F (fresh penalties, RECOVERING) and Rule P (the punch mark). The records are real ones
// from the corpus demos (the FireBullets extract, `tefb` in the session's scratchpad: MM_1, MM_2 and faceit1), their
// wire bytes written by a protobuf encoder of its own (wire.py there), and the expected values come from a separate
// Python model of each rule (fixtures.py, headhit.py) and from the game itself (the records' own aim punch and
// inaccuracy terms).
#define _CRT_SECURE_NO_WARNINGS
#include <doctest/doctest.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "history_test_file.h"
#include "hud_fire_bullets.h"
#include "hud_game_shot.h"
#include "hud_history_file.h"
#include "hud_history_store.h"
#include "hud_live_shot.h"
#include "hud_recovery.h"
#include "hud_shot_index.h"
#include "hud_shots.h"
#include "hud_tally.h"
#include "hud_weapon.h"

namespace {

// MM_1, recv tick 2284: a Glock on the move (Extra's movement term 0.00997947715).
const uint8_t kMovingGlockMm1[] = {
    0x0a, 0x0f, 0x0d, 0x5f, 0xde, 0xd9, 0xc2, 0x15, 0xe1, 0x83, 0xc0, 0x43, 0x1d, 0x60, 0x8a, 0x7a, 0x42, 0x12,
    0x0f, 0x0d, 0xc5, 0x68, 0x31, 0x40, 0x15, 0xf0, 0x77, 0xce, 0x42, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x18, 0x84,
    0x81, 0x91, 0x01, 0x20, 0x00, 0x28, 0xd0, 0xce, 0xb6, 0x9f, 0x07, 0x35, 0xe4, 0x41, 0x16, 0x00, 0x3d, 0x10,
    0x41, 0x7f, 0x3c, 0x45, 0x00, 0x00, 0x00, 0x00, 0x4d, 0x6f, 0x12, 0x03, 0x3b, 0x50, 0x02, 0x58, 0x04, 0x65,
    0x00, 0x00, 0x00, 0x00, 0x6a, 0x0f, 0x0d, 0x78, 0xba, 0xe0, 0xc2, 0x15, 0xbb, 0x52, 0xc0, 0x43, 0x1d, 0xa0,
    0x98, 0x93, 0xbf, 0x70, 0x14, 0x78, 0x00, 0x82, 0x01, 0x2d, 0x0a, 0x0f, 0x0d, 0x00, 0x00, 0x00, 0x00, 0x15,
    0x00, 0x00, 0x00, 0x00, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x10, 0x9c, 0x21, 0x1d, 0xac, 0x29, 0x92, 0x3d, 0x20,
    0x96, 0x21, 0x2d, 0x9e, 0x6b, 0x7e, 0x3f, 0x35, 0xf6, 0x80, 0x23, 0x3c, 0x3d, 0x00, 0x00, 0x00, 0x00, 0x40,
    0x00, 0x88, 0x01, 0x00, 0x90, 0x01, 0x00, 0x98, 0x01, 0x9b, 0x21,
};
// faceit1, recv tick 7649: a Glock tap whose shot tick's own recovery ran first (inaccuracy under the penalty of the
// tick before), no Extra.
const uint8_t kRecoveredGlockFaceit1[] = {
    0x0a, 0x0f, 0x0d, 0x00, 0x00, 0x80, 0x3f, 0x15, 0x00, 0x00, 0x00, 0x40, 0x1d, 0x00, 0x00, 0x40, 0x40, 0x12,
    0x0f, 0x0d, 0x00, 0x00, 0x80, 0x40, 0x15, 0x00, 0x00, 0xa0, 0x40, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x18, 0xff,
    0xff, 0xff, 0x07, 0x20, 0x00, 0x28, 0x07, 0x35, 0x79, 0x01, 0xe8, 0x00, 0x3d, 0x3e, 0x92, 0xbb, 0x3b, 0x45,
    0x1a, 0x02, 0x97, 0x3e, 0x4d, 0x6f, 0x12, 0x03, 0x3b, 0x50, 0x02, 0x58, 0x04, 0x65, 0x00, 0x00, 0x00, 0x00,
    0x6a, 0x0f, 0x0d, 0x00, 0x00, 0x80, 0x3f, 0x15, 0x00, 0x00, 0x00, 0x40, 0x1d, 0x00, 0x00, 0x74, 0xc2, 0x70,
    0x14, 0x78, 0x00, 0x88, 0x01, 0x00, 0x90, 0x01, 0x00, 0x98, 0x01, 0xab, 0x72,
};
// MM_1, recv tick 42312: a P2000 shot 0.42 ticks after a hit punch of 3.53 degrees (Extra's aim punch -8.816).
const uint8_t kPunchedP2000Mm1[] = {
    0x0a, 0x0f, 0x0d, 0x00, 0x00, 0x00, 0x00, 0x15, 0x00, 0x00, 0x00, 0x00, 0x1d, 0x00, 0x00, 0x80, 0x42, 0x12,
    0x0f, 0x0d, 0x00, 0x00, 0x80, 0x3f, 0x15, 0x00, 0x00, 0x00, 0x40, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x18, 0xff,
    0xff, 0xff, 0x07, 0x20, 0x00, 0x28, 0x63, 0x35, 0xdc, 0x41, 0x44, 0x00, 0x3d, 0x32, 0x6c, 0xe4, 0x3c, 0x45,
    0x00, 0x00, 0x40, 0x40, 0x4d, 0x6f, 0x12, 0x03, 0x3b, 0x50, 0x02, 0x58, 0x20, 0x65, 0x00, 0x00, 0x00, 0x00,
    0x6a, 0x0f, 0x0d, 0x00, 0x00, 0x00, 0x00, 0x15, 0x00, 0x00, 0x00, 0x00, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x70,
    0x14, 0x78, 0x00, 0x82, 0x01, 0x2f, 0x0a, 0x0f, 0x0d, 0x7d, 0x0e, 0x0d, 0xc1, 0x15, 0x00, 0x00, 0x00, 0x00,
    0x1d, 0x00, 0x00, 0x00, 0x00, 0x10, 0xf7, 0xd9, 0x02, 0x1d, 0x54, 0x19, 0xd9, 0x3e, 0x20, 0xf3, 0xd9, 0x02,
    0x2d, 0x00, 0x00, 0x00, 0x3f, 0x35, 0x00, 0x00, 0x00, 0x00, 0x3d, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00, 0x88,
    0x01, 0x00, 0x90, 0x01, 0x00, 0x98, 0x01, 0xf7, 0xd9, 0x02,
};
// A made-up record with an attack tick of -1 (an int32 is ten bytes on the wire then) and the invalid pawn handle.
const uint8_t kNegativeAttackTick[] = {
    0x0a, 0x0f, 0x0d, 0x00, 0x00, 0x00, 0x00, 0x15, 0x00, 0x00, 0x00, 0x00, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x12,
    0x0f, 0x0d, 0x00, 0x00, 0x00, 0x00, 0x15, 0x00, 0x00, 0x00, 0x00, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x18, 0xff,
    0xff, 0xff, 0x07, 0x20, 0x01, 0x28, 0x01, 0x35, 0xff, 0xff, 0xff, 0x00, 0x3d, 0x00, 0x00, 0x00, 0x3f, 0x45,
    0x00, 0x00, 0x00, 0x00, 0x4d, 0x00, 0x00, 0x80, 0x3e, 0x50, 0x02, 0x58, 0x09, 0x65, 0x00, 0x00, 0x00, 0x00,
    0x6a, 0x0f, 0x0d, 0x00, 0x00, 0x00, 0x00, 0x15, 0x00, 0x00, 0x00, 0x00, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x70,
    0x14, 0x78, 0x00, 0x82, 0x01, 0x34, 0x0a, 0x0f, 0x0d, 0x00, 0x00, 0x80, 0x3f, 0x15, 0x00, 0x00, 0x00, 0x40,
    0x1d, 0x00, 0x00, 0x40, 0x40, 0x10, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x01, 0x1d, 0x00,
    0x00, 0x80, 0x3e, 0x20, 0x00, 0x2d, 0x00, 0x00, 0x00, 0x00, 0x35, 0x00, 0x00, 0x00, 0x3e, 0x3d, 0x00, 0x00,
    0x80, 0x3d, 0x40, 0x00, 0x88, 0x01, 0x00, 0x90, 0x01, 0x00, 0x98, 0x01, 0x7b,
};

// Rows as the game's weapon data has them (GameTracking-CS2 00037586b57e), so the rules' tests don't move with the
// table.
const HudWeaponSpeed kGlock = {4,
                               "weapon_glock",
                               240.f,
                               240.f,
                               HudWeaponCategory::Pistol,
                               {0.2f, 0.33f, 0.2f, 0.33f, 0, 5},
                               {0.15f, 0.3f},
                               {{0.0056f, 0.0056f}, {0.0042f, 0.003f}, {0.056f, 0.045f}},
                               true};
const HudWeaponSpeed kUsp = {61,
                             "weapon_usp_silencer",
                             240.f,
                             240.f,
                             HudWeaponCategory::Pistol,
                             {0.349532f, 0.349532f, 0.291277f, 0.291277f, 3, 10},
                             {0.17f, 0.17f},
                             {{0.0049f, 0.0049f}, {0.00368f, 0.00368f}, {0.071f, 0.052f}},
                             true};
const HudWeaponSpeed kP2000 = {32,
                               "weapon_hkp2000",
                               240.f,
                               240.f,
                               HudWeaponCategory::Pistol,
                               {0.349532f, 0.349532f, 0.291277f, 0.291277f, 3, 10},
                               {0.17f, 0.17f},
                               {{0.0049f, 0.0049f}, {0.00368f, 0.00368f}, {0.05f, 0.01315f}}};
const HudWeaponSpeed kP90 = {19,
                             "weapon_p90",
                             230.f,
                             230.f,
                             HudWeaponCategory::Smg,
                             {0.372098f, 0.372098f, 0.265784f, 0.265784f, 2, 5},
                             {0.07f, 0.07f},
                             {{0.01365f, 0.01365f}, {0.01024f, 0.01024f}, {0.00285f, 0.00285f}}};
const HudWeaponSpeed kMp9 = {34,
                             "weapon_mp9",
                             240.f,
                             240.f,
                             HudWeaponCategory::Smg,
                             {0.25789f, 0.25789f, 0.184207f, 0.184207f, 2, 5},
                             {0.07f, 0.07f},
                             {{0.009f, 0.009f}, {0.008f, 0.008f}, {0.0037f, 0.0037f}}};
const HudWeaponSpeed kAwp = {9,
                             "weapon_awp",
                             200.f,
                             100.f,
                             HudWeaponCategory::Sniper,
                             {0.34539f, 0.34539f, 0.24671f, 0.24671f, 2, 5},
                             {1.455f, 1.455f},
                             {{0.0808f, 0.002f}, {0.0606f, 0.0015f}, {0.05385f, 0.05385f}},
                             true,
                             true};
const HudWeaponSpeed kAug = {8,
                             "weapon_aug",
                             220.f,
                             150.f,
                             HudWeaponCategory::Rifle,
                             {0.429727f, 0.429727f, 0.30552f, 0.30552f, 2, 5},
                             {0.1f, 0.1f},
                             {{0.0049f, 0.00368f}, {0.00368f, 0.00311f}, {0.00729f, 0.00729f}},
                             true};
// Two rows whose floors differ, but no second mode.
const HudWeaponSpeed kTec9 = {30,
                              "weapon_tec9",
                              240.f,
                              240.f,
                              HudWeaponCategory::Pistol,
                              {0.391f, 0.391f, 0.315f, 0.315f, 3, 10},
                              {0.12f, 0.12f},
                              {{0.0049f, 0.00903f}, {0.00368f, 0.00727f}, {0.045f, 0.03688f}}};
const HudWeaponSpeed kElite = {2,
                               "weapon_elite",
                               240.f,
                               240.f,
                               HudWeaponCategory::Pistol,
                               {0.524989f, 0.524989f, 0.437491f, 0.437491f, 3, 10},
                               {0.12f, 0.12f},
                               {{0.007f, 0.01f}, {0.00525f, 0.0075f}, {0.01116f, 0.01196f}}};
constexpr float kTick = 1.f / 64.f;

HudFireRecord Record(float inaccuracy, float spread, float recoilIndex) {
    HudFireRecord r;
    r.inaccuracy = inaccuracy;
    r.spread = spread;
    r.recoilIndex = recoilIndex;
    return r;
}

HudFireRecord WithExtra(HudFireRecord r, float move, float air) {
    r.hasExtra = true;
    r.inaccuracyMove = move;
    r.inaccuracyAir = air;
    return r;
}

// A shot on the ground on its tick and the one before, standing.
HudShotFacts Grounded(const HudWeaponSpeed* weapon, int modeIndex, const HudFireRecord& record, float penaltyBefore) {
    HudShotFacts f;
    f.weapon = weapon;
    f.modeIndex = modeIndex;
    f.isOnGround = 1;
    f.wasOnGround = 1;
    f.isCrouched = 0;
    f.hasRecord = true;
    f.record = record;
    f.hasPenaltyBefore = true;
    f.penaltyBefore = penaltyBefore;
    return f;
}

HudTickState Held(int ground, uint16_t item, int modeIndex, int crouched = 0) {
    HudTickState s;
    s.isCrouched = (int8_t)crouched;
    s.isOnGround = (int8_t)ground;
    s.heldItemDef = item;
    s.heldModeIndex = (int8_t)modeIndex;
    return s;
}

void Note(HudRecoveryClock& clock, int from, int to, const HudTickState& state) {
    for (int tick = from; tick <= to; tick++) {
        clock.Note(tick, state);
    }
}

// A shot's Rule V answer as the clock needs it: accurate, its penalty above the base by excess.
HudShotGame Fired(const HudWeaponSpeed& weapon, int modeIndex, float excess) {
    HudShotGame g;
    g.hasRecord = true;
    g.isJudged = true;
    g.verdict = HudShotVerdict::Accurate;
    g.hasBase = true;
    g.modeIndex = modeIndex;
    g.base = weapon.inaccuracy.stand[modeIndex];
    g.fire = weapon.inaccuracy.fire[modeIndex];
    g.hasPenalty = true;
    g.penalty = g.base + excess;
    return g;
}

}  // namespace

TEST_CASE("FireBullets record: the fields the rules use, read from the wire bytes") {
    HudFireBullets r;
    REQUIRE(HudDecodeFireBullets(kMovingGlockMm1, sizeof(kMovingGlockMm1), &r));
    CHECK(r.player == 1458660u);
    CHECK(HudFireBulletsEntityIndex(r.player) == 484);  // the extract's pawn_index
    CHECK(r.tick == 4251);
    CHECK(r.itemDef == 4u);
    CHECK(r.mode == 0u);
    CHECK(r.values.inaccuracy == 0.015579477f);
    CHECK(r.values.spread == 0.00200000009f);
    CHECK(r.values.recoilIndex == 0.f);
    REQUIRE(r.values.hasExtra);
    CHECK(r.values.inaccuracyMove == 0.00997947715f);
    CHECK(r.values.inaccuracyAir == 0.f);
    CHECK(r.attackTick == 4252);
    CHECK(r.attackFrac == 0.0713685453f);

    REQUIRE(HudDecodeFireBullets(kRecoveredGlockFaceit1, sizeof(kRecoveredGlockFaceit1), &r));
    CHECK(HudFireBulletsEntityIndex(r.player) == 377);
    CHECK(r.tick == 14635);
    CHECK(r.values.inaccuracy == 0.00572422054f);
    CHECK(r.values.recoilIndex == 0.294937909f);
    CHECK_FALSE(r.values.hasExtra);

    REQUIRE(HudDecodeFireBullets(kPunchedP2000Mm1, sizeof(kPunchedP2000Mm1), &r));
    CHECK(HudFireBulletsEntityIndex(r.player) == 476);
    CHECK(r.itemDef == 32u);
    CHECK(r.values.recoilIndex == 3.f);
    CHECK(r.aimPunch[0] == -8.81603718f);
    CHECK(r.aimPunch[1] == 0.f);

    REQUIRE(HudDecodeFireBullets(kNegativeAttackTick, sizeof(kNegativeAttackTick), &r));
    CHECK(r.attackTick == -1);
    CHECK(HudFireBulletsEntityIndex(r.player) == -1);  // the invalid handle, 16777215
    CHECK(r.mode == 1u);
    CHECK(r.aimPunch[2] == 3.f);
    CHECK(r.values.inaccuracyMove == 0.125f);
    CHECK(r.values.inaccuracyAir == 0.0625f);
}

TEST_CASE("FireBullets record: cut short or not protobuf is refused, fields it doesn't know are skipped") {
    HudFireBullets r;
    // The last byte is the tick's varint's second: cut there, the varint has no end.
    CHECK_FALSE(HudDecodeFireBullets(kMovingGlockMm1, sizeof(kMovingGlockMm1) - 1, &r));
    // Inside Extra: its length runs past the end.
    CHECK_FALSE(HudDecodeFireBullets(kMovingGlockMm1, 110, &r));
    // A key with wire type 7 (Valve's "reset" mark, not protobuf).
    const uint8_t reset[] = {0x3f, 0x00};
    CHECK_FALSE(HudDecodeFireBullets(reset, sizeof(reset), &r));
    // Field number 0 isn't one.
    const uint8_t zero[] = {0x05, 0x00, 0x00, 0x00, 0x00};
    CHECK_FALSE(HudDecodeFireBullets(zero, sizeof(zero), &r));
    // Fields Valve may add (number 40, a varint, and 41, a fixed64) are skipped.
    std::vector<uint8_t> more(kRecoveredGlockFaceit1, kRecoveredGlockFaceit1 + sizeof(kRecoveredGlockFaceit1));
    const uint8_t added[] = {0xc0, 0x02, 0x96, 0x01, 0xc9, 0x02, 1, 2, 3, 4, 5, 6, 7, 8};
    more.insert(more.end(), added, added + sizeof(added));
    REQUIRE(HudDecodeFireBullets(more.data(), more.size(), &r));
    CHECK(r.tick == 14635);
    CHECK(r.values.inaccuracy == 0.00572422054f);
    // Nothing: an empty message, every field its default.
    REQUIRE(HudDecodeFireBullets(nullptr, 0, &r));
    CHECK(HudFireBulletsEntityIndex(r.player) == -1);
}

TEST_CASE("FireBullets store: a shot's record by pawn, gun and the shot time's whole tick") {
    HudFireBulletsStore store;
    HudFireBullets a;
    a.player = 1458660;  // pawn 484
    a.tick = 4251;
    a.itemDef = 4;
    a.values.inaccuracy = 0.1f;
    store.Add(a);
    HudFireBullets b = a;
    b.tick = 4262;  // the same Glock 11 ticks later
    b.values.inaccuracy = 0.2f;
    store.Add(b);
    HudFireBullets other = a;
    other.player = 15204729;  // pawn 377, same tick
    store.Add(other);
    CHECK(store.Count() == 3);

    // The weapon's m_fLastShotTime at the shot: 66.4250488 s, tick 4251.2 (the extract's).
    CHECK(HudFireBulletsTickOf(66.4250488f, kTick) == 4251);
    // A time exactly on a tick is that tick (the record's tick is the time's whole tick): 87.578125 s is 5605.
    CHECK(HudFireBulletsTickOf(87.578125f, kTick) == 5605);

    const HudFireBullets* found = store.Find(484, 4, 4251, 1);
    REQUIRE(found != nullptr);
    CHECK(found->values.inaccuracy == 0.1f);
    CHECK(store.Find(484, 4, 4252, 1) == found);  // a tick off: the nearest within the slack
    CHECK(store.Find(484, 4, 4253, 1) == nullptr);
    CHECK(store.Find(484, 7, 4251, 1) == nullptr);  // another gun
    CHECK(store.Find(484, 0, 4251, 1) == found);    // gun unknown: any
    CHECK(store.Find(485, 4, 4251, 1) == nullptr);  // another pawn
    CHECK(store.Find(377, 4, 4251, 1) != nullptr);
    CHECK(store.Find(484, 4, 4261, 1)->tick == 4262);  // the later one

    // The same shot again (a seek played it again): in its place, not twice.
    a.values.inaccuracy = 0.3f;
    store.Add(a);
    CHECK(store.Count() == 3);
    CHECK(store.Find(484, 4, 4251, 0)->values.inaccuracy == 0.3f);

    // A record without a tick (older HLTV demos) joins nothing.
    HudFireBullets old = a;
    old.tick = 0;
    old.itemDef = 9;
    store.Add(old);
    CHECK(store.Find(484, 9, 0, 1) == nullptr);

    // The newest kHudFireBulletsKept stay.
    for (int i = 0; i < kHudFireBulletsKept; i++) {
        HudFireBullets r = a;
        r.player = 100;
        r.tick = 10000 + 10 * i;
        store.Add(r);
    }
    CHECK(store.Count() == kHudFireBulletsKept);
    CHECK(store.Find(484, 4, 4251, 1) == nullptr);
    CHECK(store.Find(100, 4, 10000 + 10 * (kHudFireBulletsKept - 1), 0) != nullptr);
    store.Clear();
    CHECK(store.Count() == 0);
}

TEST_CASE("Rule V: Extra's movement term, else the inaccuracy less the penalty of the tick before") {
    // MM_1 2284: a Glock on the move, Extra says 0.00997947715 of it is movement.
    HudShotFacts moving =
        Grounded(&kGlock, 0, WithExtra(Record(0.015579477f, 0.00200000009f, 0.f), 0.00997947715f, 0.f), 0.0055999998f);
    HudShotGame game = HudJudgeShot(moving, kTick);
    CHECK(game.hasRecord);
    CHECK(game.isJudged);
    CHECK(game.verdict == HudShotVerdict::Moving);
    // The penalty it used: the inaccuracy less the terms, the penalty of the tick before (the identity of 14,945).
    CHECK(game.penalty == doctest::Approx(0.0055999998).epsilon(1e-6));
    CHECK(game.base == 0.0056f);
    CHECK(game.fire == 0.056f);

    // MM_1 2819: a USP-S (silencer: mode 1) without a term: inaccuracy equal to the penalty bit for bit.
    HudShotFacts still = Grounded(&kUsp, 1, WithExtra(Record(0.00490000239f, 0.0015f, 0.f), 0.f, 0.f), 0.00490000239f);
    game = HudJudgeShot(still, kTick);
    CHECK(game.isJudged);
    CHECK(game.verdict == HudShotVerdict::Accurate);
    // Without Extra the same: the term is the difference, 0.
    still.record.hasExtra = false;
    game = HudJudgeShot(still, kTick);
    CHECK(game.isJudged);
    CHECK(game.verdict == HudShotVerdict::Accurate);
    CHECK(game.penalty == 0.00490000239f);

    // faceit1 6935: a Glock without Extra, 0.0038 over the penalty of the tick before: moving.
    game = HudJudgeShot(Grounded(&kGlock, 0, Record(0.0228094496f, 0.002f, 1.f), 0.0189645272f), kTick);
    CHECK(game.isJudged);
    CHECK(game.verdict == HudShotVerdict::Moving);
    CHECK(game.penalty == 0.0189645272f);
}

TEST_CASE("Rule V: the shot tick's own recovery ran first, so the term is against one more tick of it") {
    // faceit1 7649: inaccuracy 0.00572422054 is under the tick before's penalty 0.00574870268 (by 2.4e-5). One tick of
    // the Glock's standing recovery (0.2 s, recoil index 0.29 rounded down) towards 0.0056 brings it to the inaccuracy
    // within float rounding: no movement term.
    HudShotFacts f = Grounded(&kGlock, 0, Record(0.00572422054f, 0.002f, 0.294937909f), 0.00574870268f);
    HudShotGame game = HudJudgeShot(f, kTick);
    CHECK(game.isJudged);
    CHECK(game.verdict == HudShotVerdict::Accurate);
    CHECK(game.penalty == doctest::Approx(0.00572422054).epsilon(1e-5));
    CHECK(game.penalty < 0.00574870268f);
    // Crouched, the crouched base and time: 0.0042 and 0.2 s, so a larger drop, and the inaccuracy is over it: moving.
    f.isCrouched = 1;
    game = HudJudgeShot(f, kTick);
    CHECK(game.verdict == HudShotVerdict::Moving);
    // Without the gun's data it can't be worked out: the speed rule.
    f.isCrouched = 0;
    f.weapon = nullptr;
    CHECK_FALSE(HudJudgeShot(f, kTick).isJudged);

    // The recovery time is the one of the gun's networked recoil index on the tick before, not the record's, which is
    // the decayed one on exactly these shots (spec revision 2). An AK-47 at index 3.02 on the tick before (its time a
    // third of the way to the final: 0.414 s), the record's 2.98 (0.368 s): fired 0.05 penalty, the inaccuracy one
    // 0.414 s tick on.
    const HudWeaponSpeed* ak = FindHudWeapon(7);
    REQUIRE(ak != nullptr);
    double base = ak->inaccuracy.stand[0];
    double time = HudRecoveryTimeFor(ak->recovery, false, 3);
    CHECK(time == doctest::Approx(0.414));
    float decayed = (float)(base + (0.05 - base) * std::pow(10.0, -1.0 / 64.0 / time));
    HudShotFacts spray = Grounded(ak, 0, Record(decayed, 0.0006f, 2.98f), 0.05f);
    spray.hasRecoilIndexBefore = true;
    spray.recoilIndexBefore = 3.02f;
    game = HudJudgeShot(spray, kTick);
    CHECK(game.verdict == HudShotVerdict::Accurate);
    CHECK(game.penalty == doctest::Approx(decayed).epsilon(1e-6));
    // By the record's index the tick would have recovered more, and the difference read as a movement term.
    spray.hasRecoilIndexBefore = false;
    CHECK(HudJudgeShot(spray, kTick).verdict == HudShotVerdict::Moving);

    // MM_1 3637, the same with Extra: Extra's term (0) decides, the penalty is what's left of the inaccuracy.
    HudShotFacts extra = Grounded(&kUsp, 1, WithExtra(Record(0.00493511744f, 0.0015f, 0.f), 0.f, 0.f), 0.00493892469f);
    game = HudJudgeShot(extra, kTick);
    CHECK(game.verdict == HudShotVerdict::Accurate);
    CHECK(game.penalty == 0.00493511744f);
}

TEST_CASE("Rule V: in the air, a landing tick, no record, no ground state") {
    HudFireRecord record = Record(0.184207767f, 0.001f, 6.f);
    // MM_1 53991: a P90 landing on the shot tick; Extra still has the term: moving.
    HudShotFacts landing = Grounded(&kP90, 0, WithExtra(record, 0.0309999995f, 0.f), 0.114164971f);
    landing.wasOnGround = 0;
    HudShotGame game = HudJudgeShot(landing, kTick);
    CHECK(game.isJudged);
    CHECK(game.verdict == HudShotVerdict::Moving);
    // faceit1 14125: an MP9 landing on the shot tick, no Extra: the landing's penalty went in before the shot and
    // can't be told from a term, so the speed rule judges it; the penalty is the tick before's.
    HudShotFacts faceit = Grounded(&kMp9, 0, Record(0.109694801f, 0.0006f, 0.f), 0.0590000004f);
    faceit.wasOnGround = 0;
    game = HudJudgeShot(faceit, kTick);
    CHECK(game.hasRecord);
    CHECK_FALSE(game.isJudged);
    CHECK(game.hasPenalty);
    CHECK(game.penalty == 0.0590000004f);
    faceit.wasOnGround = -1;  // the tick before unknown (fast playback): the same
    CHECK_FALSE(HudJudgeShot(faceit, kTick).isJudged);

    // In the air whatever the record says.
    HudShotFacts air = Grounded(&kMp9, 0, Record(0.2f, 0.0006f, 0.f), 0.2f);
    air.isOnGround = 0;
    game = HudJudgeShot(air, kTick);
    CHECK(game.isJudged);
    CHECK(game.verdict == HudShotVerdict::InAir);
    CHECK(game.penalty == 0.2f);
    // MM_4 67663's numbers (an AK-47 shot on its take-off tick; any gun gives the same): with Extra the penalty it used
    // is the inaccuracy less the movement and air terms (0.1472), not the tick before's (0.0179), as in the report and
    // the comparison.
    HudShotFacts takeOff =
        Grounded(&kMp9, 0, WithExtra(Record(0.39647114f, 0.0006f, 5.f), 0.15020165f, 0.0990995f), 0.017918732f);
    takeOff.isOnGround = 0;
    game = HudJudgeShot(takeOff, kTick);
    CHECK(game.verdict == HudShotVerdict::InAir);
    CHECK(game.hasPenalty);
    CHECK(game.penalty == doctest::Approx(0.39647114 - 0.15020165 - 0.0990995).epsilon(1e-6));
    takeOff.hasPenaltyBefore = false;  // the tick before had no penalty: Extra's still
    CHECK(HudJudgeShot(takeOff, kTick).hasPenalty);
    // With no ground state the tick before's stays, Extra or not.
    takeOff.hasPenaltyBefore = true;
    takeOff.isOnGround = -1;
    game = HudJudgeShot(takeOff, kTick);
    CHECK(game.hasPenalty);
    CHECK(game.penalty == 0.017918732f);
    // No ground state: nothing to say (the speed rule says unknown).
    air.isOnGround = -1;
    CHECK_FALSE(HudJudgeShot(air, kTick).isJudged);
    // No record: the speed rule, with the tick before's penalty for Rule F.
    HudShotFacts none = Grounded(&kGlock, 0, Record(0.f, 0.f, 0.f), 0.0123f);
    none.hasRecord = false;
    game = HudJudgeShot(none, kTick);
    CHECK_FALSE(game.hasRecord);
    CHECK_FALSE(game.isJudged);
    CHECK(game.penalty == 0.0123f);
    CHECK_FALSE(game.hasPunch);
}

TEST_CASE("Rule V: the mode index picks the base; the Dual Berettas' is always 0") {
    // MM_1 25908: an AWP scoped (mode 1), base 0.002: Extra has no term.
    HudShotFacts awp = Grounded(&kAwp, 1, WithExtra(Record(0.00350780878f, 0.0002f, 0.f), 0.f, 0.f), 0.00350780878f);
    HudShotGame game = HudJudgeShot(awp, kTick);
    CHECK(game.verdict == HudShotVerdict::Accurate);
    CHECK(game.base == 0.002f);
    CHECK(game.fire == 0.05385f);
    CHECK(game.modeIndex == 1);
    // Rule F's floor is the standing one whatever the stance: crouching never makes a shot unrecovered (spec
    // revision 3).
    awp.isCrouched = 1;
    CHECK(HudJudgeShot(awp, kTick).base == 0.002f);
    // The mode the record says it was fired in, over the tick before's: scoped in on the shot tick itself (2 AWP and
    // 1 SSG 08 shot of 48,603 corpus records).
    awp.modeIndex = 0;
    awp.record.mode = 1;
    game = HudJudgeShot(awp, kTick);
    CHECK(game.modeIndex == 1);
    CHECK(game.base == 0.002f);
    awp.record.mode = 0;
    CHECK(HudJudgeShot(awp, kTick).base == 0.0808f);
    HudShotFacts elite = Grounded(&kElite, 1, Record(0.01f, 0.f, 0.f), 0.01f);
    CHECK(HudJudgeShot(elite, kTick).base == 0.007f);
    CHECK(HudGameModeIndex(&kElite, 1) == 0);
    CHECK(HudGameModeIndex(&kAwp, 1) == 1);
    CHECK(HudGameModeIndex(nullptr, 1) == 1);
    CHECK(HudGameModeIndex(&kAwp, -1) == 0);
}

TEST_CASE("Speed rule with a record: the limit of the record's mode; a scope that can't be read stays unknown") {
    // MM_1 73345: an AWP scoped in on the shot tick. The tick before reads unscoped, the record says scoped.
    HudShotFacts awp = Grounded(&kAwp, 0, Record(0.0808f, 0.0002f, 0.f), 0.0808f);
    awp.record.mode = 1;
    HudShotGame game = HudJudgeShot(awp, kTick);
    CHECK(game.hasThreshold);
    CHECK(game.threshold == GetHudAccuracyThreshold(100.f));
    awp.record.mode = 0;
    CHECK(HudJudgeShot(awp, kTick).threshold == GetHudAccuracyThreshold(200.f));
    awp.hasRecord = false;  // no record: the tick before's
    CHECK_FALSE(HudJudgeShot(awp, kTick).hasThreshold);
    awp.hasRecord = true;
    awp.weapon = nullptr;  // the gun unknown: none
    CHECK_FALSE(HudJudgeShot(awp, kTick).hasThreshold);
    // The Dual Berettas' mode 1 is the other hand, one row: the gun's one limit.
    const HudWeaponSpeed* elite = FindHudWeapon(2);
    REQUIRE(elite != nullptr);
    HudShotFacts berettas = Grounded(elite, 0, Record(0.01f, 0.0002f, 0.f), 0.01f);
    berettas.record.mode = 1;
    HudShotGame hand = HudJudgeShot(berettas, kTick);
    CHECK(hand.modeIndex == 0);
    CHECK(hand.hasThreshold);
    CHECK(hand.threshold == GetHudAccuracyThreshold(240.f));
    // A gun without an accuracy threshold (the Zeus): none from the record either.
    const HudWeaponSpeed* zeus = FindHudWeapon(31);
    REQUIRE(zeus != nullptr);
    CHECK_FALSE(HudJudgeShot(Grounded(zeus, 0, Record(0.01f, 0.0002f, 0.f), 0.01f), kTick).hasThreshold);

    // A landing tick without Extra, so the record can't judge: 50 u/s is under the unscoped limit (68) and over the
    // scoped one (34). The record's limit judges it.
    HudShotTracker tracker;
    HudRecoveryInput gun;
    gun.itemDef = 9;
    gun.isCrouched = 0;
    gun.heldItemDef = 9;
    gun.heldModeIndex = 0;
    float unscoped = GetHudAccuracyThreshold(200.f);
    HudShotLimit limit = {true, unscoped};
    for (int tick = 0; tick < 100; tick++) {
        tracker.Update(tick, 50.f, unscoped, true, 1, 0, limit, false, gun);
    }
    HudShotGame speed = Fired(kAwp, 1, 0.f);
    speed.isJudged = false;
    speed.hasThreshold = true;
    speed.threshold = GetHudAccuracyThreshold(100.f);
    tracker.Update(100, 50.f, unscoped, true, 1, 1, limit, false, gun, &speed);
    CHECK(tracker.Summary().verdict == HudShotVerdict::Moving);
    CHECK(tracker.Summary().threshold == GetHudAccuracyThreshold(100.f));
    // Without the record's limit, the tick before's.
    speed.hasThreshold = false;
    tracker.Update(200, 50.f, unscoped, true, 1, 1, limit, false, gun, &speed);
    CHECK(tracker.Summary().verdict == HudShotVerdict::Accurate);
    CHECK(tracker.Summary().threshold == unscoped);
    // The scope can't be read: the speed rule says unknown, with the record's limit too; a record that judges still
    // decides.
    HudShotLimit unknown = {true, unscoped, true};
    speed.hasThreshold = true;
    tracker.Update(300, 50.f, unscoped, true, 1, 1, unknown, false, gun, &speed);
    CHECK(tracker.Summary().verdict == HudShotVerdict::Unknown);
    CHECK(tracker.Summary().isLimitUnknown);
    HudShotGame judged = speed;
    judged.isJudged = true;
    judged.verdict = HudShotVerdict::Accurate;
    tracker.Update(400, 50.f, unscoped, true, 1, 1, unknown, false, gun, &judged);
    CHECK(tracker.Summary().verdict == HudShotVerdict::Accurate);
}

TEST_CASE("Rule P: the hit punch's decay, stepped every half tick") {
    // One step from 1 degree: exp(-8/128), less 18/128 along its direction.
    const float one[3] = {1.f, 0.f, 0.f};
    const float none[3] = {};
    double p[3];
    HudPunchValue(one, none, 1.0, p);
    CHECK(p[0] == doctest::Approx(std::exp(-8.0 / 128.0) - 18.0 / 128.0));
    // Half way: linear between the steps.
    HudPunchValue(one, none, 0.5, p);
    CHECK(p[0] == doctest::Approx((1.0 + std::exp(-8.0 / 128.0) - 18.0 / 128.0) / 2.0));
    // Before its base time it is its base.
    HudPunchValue(one, none, -3.0, p);
    CHECK(p[0] == 1.0);
    // Under 1/32 of a degree it reads 0; past every punch's end, 0, as for a step that isn't a number (the report and
    // the comparison too).
    const float small[3] = {0.03f, 0.f, 0.f};
    HudPunchValue(small, none, 0.0, p);
    CHECK(p[0] == 0.0);
    const float big[3] = {-36.f, 0.f, 27.f};
    HudPunchValue(big, none, kHudPunchMaxSteps + 1.0, p);
    CHECK(p[0] == 0.0);
    HudPunchValue(big, none, std::nan(""), p);
    CHECK(p[0] == 0.0);
    // The own recoil's velocity: from 0, one step moves it by h/2 (v + v exp(-4.5 h)).
    const float velocity[3] = {10.f, 0.f, 0.f};
    HudPunchValue(none, velocity, 1.0, p);
    CHECK(p[0] == doctest::Approx(1.0 / 256.0 * (10.0 + 10.0 * std::exp(-4.5 / 128.0))));
    // The cone in degrees: inaccuracy and spread are tangents.
    CHECK(HudConeDegrees(0.0278836228f, 0.002f) == doctest::Approx(1.711696).epsilon(1e-5));
}

TEST_CASE("Rule P: punched shots from the corpus, the offset twice the hit punch at the shot") {
    // MM_1 42312: a P2000 0.424 ticks after a body hit's -3.533 degrees: 6.465 degrees off, its cone 1.712.
    HudShotFacts f = Grounded(&kP2000, 0, WithExtra(Record(0.0278836228f, 0.002f, 3.f), 0.f, 0.f), 0.0278836228f);
    f.punchStates = 1;
    f.punch[0].angle[0] = -3.5332916f;
    f.punch[0].ticksSinceBase = 0.424021363f;
    HudShotGame game = HudJudgeShot(f, kTick);
    REQUIRE(game.hasPunch);
    CHECK(game.punchDegrees == doctest::Approx(6.464988).epsilon(1e-6));
    CHECK(game.coneDegrees == doctest::Approx(1.711696).epsilon(1e-5));
    CHECK(game.isPunched);
    CHECK(game.verdict == HudShotVerdict::Accurate);  // the mark doesn't change the verdict
    // Its times after the hit, as the scratch model (punch2/punchmodel.py) solves them: within the cone after 4.893
    // ticks (76 ms), 0 after 7.369 (115 ms, finding 41's unarmored body). Fired 70 ms too early.
    REQUIRE(game.hasPunchTimes);
    CHECK(game.punchShotTicks == doctest::Approx(0.424021363));
    CHECK(game.punchCleanTicks == doctest::Approx(4.892894).epsilon(1e-5));
    CHECK(game.punchGoneTicks == doctest::Approx(7.369144).epsilon(1e-5));
    CHECK((game.punchCleanTicks - game.punchShotTicks) * kHudPunchTickMs == doctest::Approx(69.826).epsilon(1e-4));

    // MM_1 84113: a USP-S 5.73 ticks after an unhelmeted head hit (-36 pitch, 27 roll). The roll slows the decay and
    // doesn't move the bullet: 33.31 degrees, the game's own aim punch -33.3125 (no own recoil then).
    HudShotFacts head = Grounded(&kUsp, 1, WithExtra(Record(0.00490026921f, 0.0015f, 0.f), 0.f, 0.f), 0.0049f);
    head.punchStates = 1;
    head.punch[0].angle[0] = -36.f;
    head.punch[0].angle[2] = 27.f;
    head.punch[0].ticksSinceBase = 5.726519f;
    game = HudJudgeShot(head, kTick);
    CHECK(game.punchDegrees == doctest::Approx(33.312565).epsilon(1e-5));
    CHECK(std::fabs(game.punchDegrees - 33.3124733) < 1e-3);
    CHECK(game.isPunched);
    // Gone after 375.8 ms (finding 41: 376), within the cone 10.7 ms before that.
    CHECK(game.punchGoneTicks * kHudPunchTickMs == doctest::Approx(375.823).epsilon(1e-5));
    CHECK(game.punchCleanTicks * kHudPunchTickMs == doctest::Approx(365.144).epsilon(1e-5));

    // MM_2 32961: hit in the shot's own tick. The tick before's punch (-3.018, 2.51 ticks old) gives 3.16 degrees,
    // the shot tick's (-36.917, its base 1.49 ticks after the attack) 73.8: the game used one of the two, the smaller.
    HudShotFacts both = Grounded(&kUsp, 1, WithExtra(Record(0.0149598299f, 0.0015f, 0.f), 0.f, 0.f), 0.0149598299f);
    both.punchStates = 2;
    both.punch[0].angle[0] = -3.0175898f;
    both.punch[0].ticksSinceBase = 2.509556f;
    both.punch[1].angle[0] = -36.917f;
    both.punch[1].angle[2] = -27.f;
    both.punch[1].ticksSinceBase = -1.490444f;
    game = HudJudgeShot(both, kTick);
    CHECK(game.punchDegrees == doctest::Approx(3.160522).epsilon(1e-5));
    CHECK(game.isPunched);
    // The times are the state Rule P took, the tick before's.
    CHECK(game.punchShotTicks == doctest::Approx(2.509556));
    CHECK(game.punchCleanTicks == doctest::Approx(5.187787).epsilon(1e-5));
    CHECK(game.punchGoneTicks == doctest::Approx(6.674207).epsilon(1e-5));
    // Under the cone: no mark and no times. None at all: 0, not punched.
    both.record.inaccuracy = 0.06f;
    CHECK_FALSE(HudJudgeShot(both, kTick).isPunched);
    CHECK_FALSE(HudJudgeShot(both, kTick).hasPunchTimes);
    // The solver alone: 0 when already within, and only shrinking offsets.
    CHECK(HudHitPunchTicksUntil(both.punch[0].angle, 100.0) == 0.0);
    const float none[3] = {};
    CHECK(HudHitPunchTicksUntil(none, 0.0) == 0.0);
    head.punch[0].ticksSinceBase = 500.f;
    game = HudJudgeShot(head, kTick);
    CHECK(game.hasPunch);
    CHECK(game.punchDegrees == 0.f);
    CHECK_FALSE(game.isPunched);
}

TEST_CASE("Shot facts: the ticks kept at the network updates, the gun's own penalties and the punch's attack time") {
    HudGameTicks ticks;
    HudGameTick before;
    before.tick = 44278;
    before.isOnGround = 1;
    before.isCrouched = 0;
    before.itemDef = 32;
    before.modeIndex = 0;
    before.hasPenalty = true;
    before.penalty = 0.0278836228f;
    before.hasRecoilIndex = true;
    before.recoilIndex = 3.f;
    before.hasPunch = true;
    before.punchAngle[0] = -3.5332916f;
    before.punchBaseTick = 88558;
    HudGameTick after = before;
    after.tick = 44279;
    after.penalty = 0.0707449988f;
    after.recoilBaseTick = 88558;  // the shot wrote its own recoil's base: 44279.924, the attack half a tick before
    after.recoilBaseInterp = 0.924021363f;
    ticks.Note(before);
    ticks.Note(after);
    HudShotFacts f;
    HudFactsFromTicks(ticks, 44279, &kP2000, &f);
    CHECK(f.isOnGround == 1);
    CHECK(f.wasOnGround == 1);
    CHECK(f.isCrouched == 0);
    CHECK(f.modeIndex == 0);
    CHECK(f.penaltyBefore == 0.0278836228f);
    CHECK(f.hasRecoilIndexBefore);
    CHECK(f.recoilIndexBefore == 3.f);
    REQUIRE(f.punchStates == 1);  // the shot tick's punch is the tick before's
    CHECK(f.punch[0].ticksSinceBase == doctest::Approx(0.424021363).epsilon(1e-6));

    // Hit in the shot's tick: both states. Another gun on the tick before (a switch): not its penalty.
    after.punchAngle[0] = -10.f;
    after.punchBaseTick = 88560;
    ticks.Note(after);
    before.itemDef = 42;
    ticks.Note(before);
    HudFactsFromTicks(ticks, 44279, &kP2000, &f);
    CHECK(f.punchStates == 2);
    CHECK(f.punch[1].ticksSinceBase == doctest::Approx(-0.575978637).epsilon(1e-6));
    CHECK_FALSE(f.hasPenaltyBefore);
    CHECK_FALSE(f.hasRecoilIndexBefore);
    // A tick never read: unknown.
    HudFactsFromTicks(ticks, 44300, &kP2000, &f);
    CHECK(f.isOnGround == -1);
    CHECK(f.wasOnGround == -1);
    CHECK(f.punchStates == 0);
    // The ring keeps kHudGameTicks ticks: an older one is gone.
    HudGameTick late = after;
    late.tick = 44279 + kHudGameTicks;
    ticks.Note(late);
    CHECK(ticks.At(44279) == nullptr);
    CHECK(ticks.At(44279 + kHudGameTicks) != nullptr);
}

TEST_CASE("Hit punch time: how long a hit's aim punch moves the bullets, the ms over its mark on the graph") {
    // Jeff's AK_spread_test: an AK's armored chest hit kicks -0.537 degrees and is gone 26 ms later.
    const float ak[3] = {-0.537f, 0.f, 0.f};
    CHECK(HudHitPunchMs(ak) == 26);
    // The corpus' cases above: an unarmored body hit gone after 7.369 ticks (115 ms), an unhelmeted head after 376.
    const float body[3] = {-3.5332916f, 0.f, 0.f};
    CHECK(HudHitPunchMs(body) == 115);
    const float head[3] = {-36.f, 0.f, 27.f};
    CHECK(HudHitPunchMs(head) == 376);
    const float none[3] = {};
    CHECK(HudHitPunchMs(none) == 0);

    // From the player's ticks: the base tick changed 2 ticks before the mark, else 1 (kHudHitPunchBefore).
    CHECK(kHudHitPunchBefore[0] == 2);
    CHECK(kHudHitPunchBefore[1] == 1);
    auto state = [](int tick, int32_t base, float pitch) {
        HudGameTick t;
        t.tick = tick;
        t.hasPunch = true;
        t.punchAngle[0] = pitch;
        t.punchBaseTick = base;
        return t;
    };
    auto steady = [&](HudGameTicks* ticks, int from, int to, int32_t base) {
        for (int tick = from; tick <= to; tick++) {
            ticks->Note(state(tick, base, 0.f));
        }
    };
    HudGameTicks ticks;
    steady(&ticks, 990, 1000, 1800);
    // No change: a hit without a punch (an arm, a leg, a helmeted head).
    CHECK(HudHitPunchMsAt(ticks, 1000) == 0);
    // The kick 2 ticks before the mark, as on 743 of 751 hits.
    ticks.Note(state(998, 1990, ak[0]));
    steady(&ticks, 999, 1000, 1990);
    CHECK(HudHitPunchMsAt(ticks, 1000) == 26);
    // A second hit's kick a tick later: still the mark's own, 2 before.
    ticks.Note(state(999, 1994, body[0]));
    CHECK(HudHitPunchMsAt(ticks, 1000) == 26);
    // 1 before, when there's none 2 before.
    steady(&ticks, 990, 998, 1800);
    CHECK(HudHitPunchMsAt(ticks, 1000) == 115);
    // On the mark's own tick, or 3 before: not this hit's (an arm hit right after a body hit).
    steady(&ticks, 990, 1000, 1800);
    ticks.Note(state(1000, 1999, body[0]));
    CHECK(HudHitPunchMsAt(ticks, 1000) == 0);
    steady(&ticks, 990, 1000, 1800);
    steady(&ticks, 997, 1000, 1997);
    CHECK(HudHitPunchMsAt(ticks, 1000) == 0);
    // A base back to 0 isn't a kick.
    steady(&ticks, 990, 997, 1800);
    steady(&ticks, 998, 1000, 0);
    CHECK(HudHitPunchMsAt(ticks, 1000) == 0);

    // Ticks not read: a change seen on the next tick read covers the ones between, up to kHudHitPunchTicks back.
    HudGameTicks gaps;
    gaps.Note(state(994, 3000, 0.f));
    gaps.Note(state(1000, 3010, ak[0]));
    CHECK(HudHitPunchMsAt(gaps, 1000) == 26);
    gaps.Note(state(1000, 3000, 0.f));
    CHECK(HudHitPunchMsAt(gaps, 1000) == 0);
    // What can't be told: the tick read before is too far back, the ticks read stop before the mark, none at all.
    HudGameTicks far;
    far.Note(state(993, 3000, 0.f));
    far.Note(state(1000, 3010, ak[0]));
    CHECK(HudHitPunchMsAt(far, 1000) == -1);
    HudGameTicks early;
    steady(&early, 990, 998, 3000);
    CHECK(HudHitPunchMsAt(early, 1000) == -1);
    CHECK(HudHitPunchMsAt(HudGameTicks(), 1000) == -1);
}

TEST_CASE("Rule F: a landing since, with the penalty still over the line, makes a burst's first shot RECOVERING") {
    // A Glock landed on tick 101 and fired 9 ticks later, its penalty 0.05 over the base: far over a tenth of what a
    // shot adds (0.0056).
    HudRecoveryClock clock;
    Note(clock, 60, 100, Held(0, 4, 0));
    Note(clock, 101, 200, Held(1, 4, 0));
    HudShotGame shot = Fired(kGlock, 0, 0.05f);
    HudFreshPenalty fresh;
    HudBurstStart start = clock.Shot(110, &kGlock, 0, 1, kTick, &shot, &fresh);
    CHECK(start == HudBurstStart::Unknown);  // the clock's first shot is a burst's first too
    CHECK(fresh.isTested);
    CHECK(fresh.isFresh);
    CHECK(fresh.cause == HudFreshCause::Landed);
    CHECK(fresh.ticks == 9);
    CHECK(fresh.reference == doctest::Approx(0.056));  // what one shot adds, without a shot of the gun before
    CHECK(HudFreshVerdict(HudShotVerdict::Accurate, start, fresh) == HudShotVerdict::Recovering);
    CHECK(HudFreshVerdict(HudShotVerdict::Moving, start, fresh) == HudShotVerdict::Moving);
    CHECK(HudFreshVerdict(HudShotVerdict::Accurate, HudBurstStart::Continues, fresh) == HudShotVerdict::Accurate);

    // No clock on the event (spec revision 2): 3 recovery times after the landing, a penalty still over the line is
    // the landing's.
    HudRecoveryClock later;
    Note(later, 0, 100, Held(0, 4, 0));
    Note(later, 101, 400, Held(1, 4, 0));
    later.Shot(140, &kGlock, 0, 1, kTick, &shot, &fresh);
    CHECK(fresh.isFresh);
    CHECK(fresh.ticks == 39);
    // Without a shot of the gun before, events are looked for kHudFreshEventWindowTicks back: on the edge, yes; a
    // tick past it, no.
    HudRecoveryClock edge;
    Note(edge, 0, 100, Held(0, 4, 0));
    Note(edge, 101, 400, Held(1, 4, 0));
    edge.Shot(101 + kHudFreshEventWindowTicks, &kGlock, 0, 1, kTick, &shot, &fresh);
    CHECK(fresh.isFresh);
    CHECK(fresh.ticks == kHudFreshEventWindowTicks);
    HudRecoveryClock past;
    Note(past, 0, 100, Held(0, 4, 0));
    Note(past, 101, 400, Held(1, 4, 0));
    past.Shot(102 + kHudFreshEventWindowTicks, &kGlock, 0, 1, kTick, &shot, &fresh);
    CHECK(fresh.isTested);
    CHECK_FALSE(fresh.isFresh);

    // A penalty within a tenth of a shot's: no matter the landing, accurate.
    HudRecoveryClock small;
    Note(small, 60, 100, Held(0, 4, 0));
    Note(small, 101, 200, Held(1, 4, 0));
    HudShotGame recovered = Fired(kGlock, 0, 0.0055f);
    small.Shot(110, &kGlock, 0, 1, kTick, &recovered, &fresh);
    CHECK(fresh.isTested);
    CHECK_FALSE(fresh.isFresh);
    CHECK(fresh.excess == doctest::Approx(0.0055).epsilon(1e-4));

    // No penalty known: not tested.
    HudShotGame unknown = shot;
    unknown.hasPenalty = false;
    HudRecoveryClock blind;
    Note(blind, 60, 100, Held(0, 4, 0));
    Note(blind, 101, 200, Held(1, 4, 0));
    blind.Shot(110, &kGlock, 0, 1, kTick, &unknown, &fresh);
    CHECK_FALSE(fresh.isTested);
}

TEST_CASE("Rule F: a draw and a scope change are causes, the latest pending one; a crouch isn't") {
    HudShotGame shot = Fired(kGlock, 0, 0.05f);
    HudFreshPenalty fresh;
    // Knife (42) out, the Glock drawn on 105, fired on 110.
    HudRecoveryClock drew;
    Note(drew, 60, 104, Held(1, 42, 0));
    Note(drew, 105, 200, Held(1, 4, 0));
    drew.Shot(110, &kGlock, 0, 1, kTick, &shot, &fresh);
    CHECK(fresh.isFresh);
    CHECK(fresh.cause == HudFreshCause::Drew);
    CHECK(fresh.ticks == 5);

    // A landing on 100, the Glock drawn on 105: the latest, the draw. Both on 105: the draw, then the landing.
    HudRecoveryClock both;
    Note(both, 60, 99, Held(0, 42, 0));
    Note(both, 100, 104, Held(1, 42, 0));
    Note(both, 105, 200, Held(1, 4, 0));
    both.Shot(110, &kGlock, 0, 1, kTick, &shot, &fresh);
    CHECK(fresh.cause == HudFreshCause::Drew);
    HudRecoveryClock tie;
    Note(tie, 60, 104, Held(0, 42, 0));
    Note(tie, 105, 200, Held(1, 4, 0));
    tie.Shot(110, &kGlock, 0, 1, kTick, &shot, &fresh);
    CHECK(fresh.cause == HudFreshCause::Drew);

    // An AWP scoped in on 105 (mode 0 to 1), fired on 120.
    HudShotGame awpShot = Fired(kAwp, 1, 0.04f);
    HudRecoveryClock awp;
    Note(awp, 60, 104, Held(1, 9, 0));
    Note(awp, 105, 119, Held(1, 9, 1));
    // The shot tick reads unscoped (an AWP drops its scope on the tick it fires): not a mode change of its own.
    Note(awp, 120, 200, Held(1, 9, 0));
    awp.Shot(120, &kAwp, 0, 1, kTick, &awpShot, &fresh);
    CHECK(fresh.isFresh);
    CHECK(fresh.cause == HudFreshCause::Scoped);
    CHECK(fresh.ticks == 15);
    // Scoped long before: the shot tick's unscoping alone is no cause.
    HudRecoveryClock still;
    Note(still, 0, 119, Held(1, 9, 1));
    Note(still, 120, 200, Held(1, 9, 0));
    still.Shot(120, &kAwp, 0, 1, kTick, &awpShot, &fresh);
    CHECK(fresh.isTested);
    CHECK_FALSE(fresh.isFresh);

    // Crouching isn't a cause, nor the stance changing; a held weapon not known (-1) is no draw.
    HudRecoveryClock crouch;
    Note(crouch, 60, 104, Held(1, 4, 0, 0));
    Note(crouch, 105, 200, Held(1, 4, 0, 1));
    crouch.Shot(110, &kGlock, 0, 1, kTick, &shot, &fresh);
    CHECK_FALSE(fresh.isFresh);
    HudRecoveryClock blind;
    Note(blind, 60, 104, Held(1, 0, -1));
    Note(blind, 105, 200, Held(1, 4, 0));
    blind.Shot(110, &kGlock, 0, 1, kTick, &shot, &fresh);
    CHECK_FALSE(fresh.isFresh);
    // Notes of the stance only (the weapon held not known) have no events.
    HudRecoveryClock old;
    HudTickState standing;
    standing.isCrouched = 0;
    for (int tick = 60; tick <= 200; tick++) {
        old.Note(tick, standing);
    }
    old.Shot(110, &kGlock, 0, 1, kTick, &shot, &fresh);
    CHECK_FALSE(fresh.isFresh);

    // An event needs a state on the tick before it (spec revision 3): a landing across two ticks not read isn't one.
    HudRecoveryClock gap;
    Note(gap, 60, 100, Held(0, 4, 0));
    Note(gap, 103, 200, Held(1, 4, 0));
    gap.Shot(110, &kGlock, 0, 1, kTick, &shot, &fresh);
    CHECK(fresh.isTested);
    CHECK_FALSE(fresh.isFresh);
}

TEST_CASE("Rule F with the gun's mode unreadable: no cause it can't see (finding 51)") {
    // The mode is known from m_weaponMode, or the scope flag for a gun with a scoped speed; a gun without a second
    // mode is in mode 0. The scope flag doesn't tell the USP-S's silencer.
    CHECK(HudIsGameModeKnown(&kAwp, 1, -1));
    CHECK(HudIsGameModeKnown(&kAwp, -1, 1));
    CHECK_FALSE(HudIsGameModeKnown(&kAwp, -1, -1));
    CHECK_FALSE(HudIsGameModeKnown(&kUsp, -1, 0));
    CHECK_FALSE(HudIsGameModeKnown(&kGlock, -1, -1));
    CHECK(HudIsGameModeKnown(&kTec9, -1, -1));
    CHECK(HudIsGameModeKnown(&kP90, -1, -1));
    CHECK(HudIsGameModeKnown(&kElite, -1, -1));
    CHECK(HudIsGameModeKnown(nullptr, -1, -1));
    // A change into the mode with the lower standing floor can leave a penalty over it: a scope-in. A silencer or the
    // Glock's burst can't, nor a gun without a second mode, the Tec-9's floors aside.
    CHECK(HudModeChangeLeavesPenalty(kAwp, 1));
    CHECK_FALSE(HudModeChangeLeavesPenalty(kAwp, 0));
    CHECK(HudModeChangeLeavesPenalty(kAug, 1));
    CHECK_FALSE(HudModeChangeLeavesPenalty(kUsp, 1));
    CHECK_FALSE(HudModeChangeLeavesPenalty(kUsp, 0));
    CHECK_FALSE(HudModeChangeLeavesPenalty(kGlock, 1));
    CHECK_FALSE(HudModeChangeLeavesPenalty(kTec9, 0));
    CHECK_FALSE(HudModeChangeLeavesPenalty(kElite, 1));

    HudFreshPenalty fresh;
    // A USP-S fired with its silencer on, its mode unknown before: no scope change on the shot's tick, so accurate.
    HudShotGame usp = Fired(kUsp, 1, 0.05f);
    HudRecoveryClock silenced;
    Note(silenced, 60, 200, Held(1, 61, -1));
    HudBurstStart start = silenced.Shot(110, &kUsp, 1, 1, kTick, &usp, &fresh);
    CHECK(fresh.isTested);
    CHECK_FALSE(fresh.isFresh);
    CHECK_FALSE(fresh.isUnknown);
    CHECK(HudFreshVerdict(HudShotVerdict::Accurate, start, fresh) == HudShotVerdict::Accurate);
    // Its landing and its draw keep their cause and ticks: no mode change could come after them.
    HudRecoveryClock landed;
    Note(landed, 60, 100, Held(0, 61, -1));
    Note(landed, 101, 200, Held(1, 61, -1));
    landed.Shot(110, &kUsp, 1, 1, kTick, &usp, &fresh);
    CHECK(fresh.cause == HudFreshCause::Landed);
    CHECK(fresh.ticks == 9);
    HudRecoveryClock drew;
    Note(drew, 60, 104, Held(1, 42, -1));
    Note(drew, 105, 200, Held(1, 61, -1));
    drew.Shot(110, &kUsp, 1, 1, kTick, &usp, &fresh);
    CHECK(fresh.cause == HudFreshCause::Drew);
    CHECK(fresh.ticks == 5);

    // An AUG fired scoped: a landing or a draw found, but a scope-in since may be the latest event, so no cause.
    HudShotGame aug = Fired(kAug, 1, 0.05f);
    HudRecoveryClock augLanded;
    Note(augLanded, 60, 100, Held(0, 8, -1));
    Note(augLanded, 101, 200, Held(1, 8, -1));
    start = augLanded.Shot(110, &kAug, 1, 1, kTick, &aug, &fresh);
    CHECK(fresh.isFresh);
    CHECK(fresh.cause == HudFreshCause::Unknown);
    CHECK(fresh.ticks == -1);
    CHECK(HudFreshVerdict(HudShotVerdict::Accurate, start, fresh) == HudShotVerdict::Recovering);
    HudRecoveryClock augDrew;
    Note(augDrew, 60, 104, Held(1, 42, -1));
    Note(augDrew, 105, 200, Held(1, 8, -1));
    augDrew.Shot(110, &kAug, 1, 1, kTick, &aug, &fresh);
    CHECK(fresh.isFresh);
    CHECK(fresh.cause == HudFreshCause::Unknown);
    // Landed on the shot's own tick: nothing after it.
    HudRecoveryClock augNow;
    Note(augNow, 60, 109, Held(0, 8, -1));
    Note(augNow, 110, 200, Held(1, 8, -1));
    augNow.Shot(110, &kAug, 1, 1, kTick, &aug, &fresh);
    CHECK(fresh.cause == HudFreshCause::Landed);
    CHECK(fresh.ticks == 0);
    // No event seen: a scope-in may be one, or nothing was: UNKNOWN.
    HudRecoveryClock augNone;
    Note(augNone, 60, 200, Held(1, 8, -1));
    start = augNone.Shot(110, &kAug, 1, 1, kTick, &aug, &fresh);
    CHECK_FALSE(fresh.isFresh);
    CHECK(fresh.isUnknown);
    CHECK(HudFreshVerdict(HudShotVerdict::Accurate, start, fresh) == HudShotVerdict::Unknown);
    CHECK(HudFreshVerdict(HudShotVerdict::Moving, start, fresh) == HudShotVerdict::Moving);
    // Unscoped, the AUG's higher floor: a scope change can't leave the penalty over it.
    HudShotGame augUnscoped = Fired(kAug, 0, 0.05f);
    HudRecoveryClock augOut;
    Note(augOut, 60, 200, Held(1, 8, -1));
    augOut.Shot(110, &kAug, 0, 1, kTick, &augUnscoped, &fresh);
    CHECK_FALSE(fresh.isFresh);
    CHECK_FALSE(fresh.isUnknown);
    // The mode known on every tick: as before.
    HudRecoveryClock augSeen;
    Note(augSeen, 60, 200, Held(1, 8, 1));
    augSeen.Shot(110, &kAug, 1, 1, kTick, &aug, &fresh);
    CHECK_FALSE(fresh.isFresh);
    CHECK_FALSE(fresh.isUnknown);

    // An AWP fired scoped leaves its scope as it fires: scoped since its shot before, fresh by that, cause not given.
    HudShotGame scoped = Fired(kAwp, 1, 0.001f);
    HudShotGame over = Fired(kAwp, 1, 0.006f);
    HudRecoveryClock awp;
    Note(awp, 0, 300, Held(1, 9, -1));
    awp.Shot(50, &kAwp, 1, 1, kTick, &scoped, &fresh);
    start = awp.Shot(150, &kAwp, 1, 1, kTick, &over, &fresh);
    CHECK(fresh.isFresh);
    CHECK(fresh.cause == HudFreshCause::Unknown);
    CHECK(fresh.ticks == -1);
    CHECK(HudFreshVerdict(HudShotVerdict::Accurate, start, fresh) == HudShotVerdict::Recovering);
    // Its mode read, but the scope-in fell in ticks not read between two read ones (fast playback): the same.
    HudRecoveryClock awpGap;
    Note(awpGap, 0, 100, Held(1, 9, 0));
    Note(awpGap, 104, 300, Held(1, 9, 1));
    awpGap.Shot(50, &kAwp, 1, 1, kTick, &scoped, &fresh);
    awpGap.Shot(150, &kAwp, 1, 1, kTick, &over, &fresh);
    CHECK(fresh.isFresh);
    CHECK(fresh.cause == HudFreshCause::Unknown);
    // Fast playback: one tick read in three, never two in a row.
    HudRecoveryClock awpSparse;
    for (int t = 0; t <= 300; t += 3) {
        awpSparse.Note(t, Held(1, 9, t < 105 ? 0 : 1));
    }
    awpSparse.Shot(50, &kAwp, 1, 1, kTick, &scoped, &fresh);
    awpSparse.Shot(150, &kAwp, 1, 1, kTick, &over, &fresh);
    CHECK(fresh.isFresh);
    CHECK(fresh.cause == HudFreshCause::Unknown);
    // A landing on 120 after the gap keeps its cause; before it, not.
    HudRecoveryClock awpLate;
    Note(awpLate, 0, 100, Held(1, 9, 0));
    Note(awpLate, 104, 119, Held(0, 9, 1));
    Note(awpLate, 120, 300, Held(1, 9, 1));
    awpLate.Shot(50, &kAwp, 1, 1, kTick, &scoped, &fresh);
    awpLate.Shot(150, &kAwp, 1, 1, kTick, &over, &fresh);
    CHECK(fresh.cause == HudFreshCause::Landed);
    CHECK(fresh.ticks == 30);
    HudRecoveryClock awpEarly;
    Note(awpEarly, 0, 89, Held(0, 9, 0));
    Note(awpEarly, 90, 100, Held(1, 9, 0));
    Note(awpEarly, 104, 300, Held(1, 9, 1));
    awpEarly.Shot(50, &kAwp, 1, 1, kTick, &scoped, &fresh);
    awpEarly.Shot(150, &kAwp, 1, 1, kTick, &over, &fresh);
    CHECK(fresh.cause == HudFreshCause::Unknown);
    // Nothing read before the clock's first tick isn't a gap: an AUG read scoped since then, no event.
    HudRecoveryClock augFirst;
    Note(augFirst, 100, 200, Held(1, 8, 1));
    augFirst.Shot(110, &kAug, 1, 1, kTick, &aug, &fresh);
    CHECK_FALSE(fresh.isFresh);
    CHECK_FALSE(fresh.isUnknown);
    // A gun whose mode change can't leave a penalty: a gap changes nothing.
    HudRecoveryClock uspGap;
    Note(uspGap, 60, 100, Held(1, 61, 1));
    Note(uspGap, 104, 200, Held(1, 61, 1));
    uspGap.Shot(110, &kUsp, 1, 1, kTick, &usp, &fresh);
    CHECK_FALSE(fresh.isFresh);
    CHECK_FALSE(fresh.isUnknown);

    // Within a tenth of what the shot before added: accurate, whatever came before.
    HudShotGame within = Fired(kAwp, 1, 0.003f);
    HudRecoveryClock awpWithin;
    Note(awpWithin, 0, 300, Held(1, 9, -1));
    awpWithin.Shot(50, &kAwp, 1, 1, kTick, &scoped, &fresh);
    awpWithin.Shot(150, &kAwp, 1, 1, kTick, &within, &fresh);
    CHECK_FALSE(fresh.isFresh);
    CHECK_FALSE(fresh.isUnknown);
}

TEST_CASE("Rule F: against what the shot before added, and only events since it, when it was the same gun") {
    // A Glock tap on 50 used 0.001 over the floor and added a shot's 0.056 (spec revision 4: what it used plus a
    // shot's, less the floor): a tenth is 0.0057. The next shot, recovered by the burst rule (40 ticks later), still
    // 0.007 over the floor with a landing 4 ticks before: recovering.
    HudRecoveryClock clock;
    Note(clock, 0, 84, Held(1, 4, 0));
    Note(clock, 85, 85, Held(0, 4, 0));
    Note(clock, 86, 200, Held(1, 4, 0));
    HudShotGame first = Fired(kGlock, 0, 0.001f);
    HudFreshPenalty fresh;
    clock.Shot(50, &kGlock, 0, 1, kTick, &first, &fresh);
    HudShotGame next = Fired(kGlock, 0, 0.007f);
    HudBurstStart start = clock.Shot(90, &kGlock, 0, 1, kTick, &next, &fresh);
    CHECK(start == HudBurstStart::Starts);
    CHECK(fresh.reference == doctest::Approx(0.057).epsilon(1e-4));
    CHECK(fresh.isFresh);
    CHECK(fresh.cause == HudFreshCause::Landed);
    CHECK(fresh.ticks == 4);

    // A spray's shot before it used much more: 0.007 is within a tenth of what it left.
    HudRecoveryClock spray;
    Note(spray, 0, 84, Held(1, 4, 0));
    Note(spray, 85, 85, Held(0, 4, 0));
    Note(spray, 86, 200, Held(1, 4, 0));
    HudShotGame sprayed = Fired(kGlock, 0, 0.1f);
    spray.Shot(50, &kGlock, 0, 1, kTick, &sprayed, &fresh);
    spray.Shot(90, &kGlock, 0, 1, kTick, &next, &fresh);
    CHECK_FALSE(fresh.isFresh);

    // The landing before the shot before isn't this shot's: only events after it count.
    HudRecoveryClock before;
    Note(before, 0, 44, Held(0, 4, 0));
    Note(before, 45, 200, Held(1, 4, 0));
    before.Shot(50, &kGlock, 0, 1, kTick, &first, &fresh);
    before.Shot(56, &kGlock, 0, 1, kTick, &next, &fresh);  // 11 ticks after the landing
    CHECK(fresh.isTested);
    CHECK_FALSE(fresh.isFresh);
    // Another gun before (a USP-S): its reference is a Glock shot's, and the 128 ticks before count.
    HudRecoveryClock switched;
    Note(switched, 0, 44, Held(0, 61, 1));
    Note(switched, 45, 200, Held(1, 4, 0));
    HudShotGame usp = Fired(kUsp, 1, 0.001f);
    switched.Shot(40, &kUsp, 1, 1, kTick, &usp, &fresh);
    switched.Shot(56, &kGlock, 0, 1, kTick, &next, &fresh);
    CHECK(fresh.reference == doctest::Approx(0.056));
    CHECK(fresh.isFresh);
    CHECK(fresh.cause == HudFreshCause::Drew);  // the Glock drawn on 45, the same tick as the landing

    // A scoped AWP shot (it unscopes as it fires): what it added is the penalty it used plus a shot's, less the
    // scoped floor.
    HudShotGame scoped = Fired(kAwp, 1, 0.001f);
    double added = 0.0;
    REQUIRE(HudShotAdded(scoped, &added));
    CHECK(added == doctest::Approx(0.001 + 0.05385).epsilon(1e-4));
    HudShotGame tap = Fired(kGlock, 0, 0.001f);
    REQUIRE(HudShotAdded(tap, &added));
    CHECK(added == doctest::Approx(0.057).epsilon(1e-4));
    tap.hasPenalty = false;
    CHECK_FALSE(HudShotAdded(tap, &added));
    // The next AWP shot, scoped in again 40 ticks before (a landing on 110 too): 0.003 over the floor is under a tenth
    // of what the shot before added.
    HudRecoveryClock awp;
    Note(awp, 0, 99, Held(1, 9, 1));
    Note(awp, 100, 109, Held(0, 9, 0));
    Note(awp, 110, 300, Held(1, 9, 1));
    awp.Shot(50, &kAwp, 1, 1, kTick, &scoped, &fresh);
    HudShotGame again = Fired(kAwp, 1, 0.003f);
    awp.Shot(150, &kAwp, 1, 1, kTick, &again, &fresh);
    CHECK(fresh.reference == doctest::Approx(0.05485).epsilon(1e-4));
    CHECK_FALSE(fresh.isFresh);
    // 0.006 is over it. The latest events, on 110: scoped in again and landed; a mode change comes before a landing.
    HudRecoveryClock more;
    Note(more, 0, 99, Held(1, 9, 1));
    Note(more, 100, 109, Held(0, 9, 0));
    Note(more, 110, 300, Held(1, 9, 1));
    more.Shot(50, &kAwp, 1, 1, kTick, &scoped, &fresh);
    HudShotGame over = Fired(kAwp, 1, 0.006f);
    more.Shot(150, &kAwp, 1, 1, kTick, &over, &fresh);
    CHECK(fresh.isFresh);
    CHECK(fresh.cause == HudFreshCause::Scoped);
    CHECK(fresh.ticks == 40);
}

TEST_CASE("Tracker: the game's record decides the verdict, RECOVERING for a fresh burst's first shot") {
    // An AK-47 (the table's row, item 7) landing on 1000 and fired 10 ticks later standing still: accurate by speed,
    // RECOVERING by the landing.
    HudShotTracker tracker;
    HudRecoveryInput ak;
    ak.itemDef = 7;
    ak.isCrouched = 0;
    ak.heldItemDef = 7;
    ak.heldModeIndex = 0;
    float threshold = GetHudAccuracyThreshold(215.f);
    HudShotLimit limit = {true, threshold};
    for (int tick = 900; tick < 1000; tick++) {
        tracker.Update(tick, 240.f, threshold, true, 0, 0, limit, false, ak);
    }
    for (int tick = 1000; tick < 1010; tick++) {
        tracker.Update(tick, 0.f, threshold, true, 1, 0, limit, false, ak);
    }
    const HudWeaponSpeed* row = FindHudWeapon(7);
    REQUIRE(row != nullptr);
    HudShotGame landed = Fired(*row, 0, 0.1f);
    landed.hasPunch = true;
    landed.punchDegrees = 2.5f;
    landed.coneDegrees = 0.4f;
    landed.isPunched = true;
    tracker.Update(1010, 0.f, threshold, true, 1, 1, limit, false, ak, &landed);
    const HudShotSummary& shot = tracker.Summary();
    CHECK(shot.verdict == HudShotVerdict::Recovering);
    CHECK(shot.isFromRecord);
    CHECK(shot.freshCause == HudFreshCause::Landed);
    CHECK(shot.freshTicks == 10);
    CHECK(shot.ticksAccurateBefore == 10);  // accurate by speed since the landing tick
    CHECK(shot.isPunched);
    CHECK(shot.punchDegrees == 2.5f);
    CHECK(tracker.Marker(tracker.MarkerCount() - 1).verdict == HudShotVerdict::Recovering);
    CHECK(tracker.LastAdded().verdict == HudShotVerdict::Recovering);
    CHECK(tracker.LastAdded().freshTicks == 10);
    char text[48];
    HudFormatShotTiming(shot, kTick, text, sizeof(text));
    CHECK(std::string(text) == "landed 156 ms before");
    // The next shot, a spray's, keeps Rule V's verdict.
    HudShotGame spray = Fired(*row, 0, 0.2f);
    tracker.Update(1011, 0.f, threshold, true, 1, 0, limit, false, ak);
    tracker.Update(1016, 0.f, threshold, true, 1, 1, limit, false, ak, &spray);
    CHECK(tracker.Summary().burstShots == 2);
    CHECK(tracker.Marker(tracker.MarkerCount() - 1).verdict == HudShotVerdict::Accurate);
    CHECK(tracker.LastAdded().verdict == HudShotVerdict::Accurate);
    // A recovering shot's timing doesn't wait for a stop.
    for (int tick = 1017; tick < 1060; tick++) {
        tracker.Update(tick, 0.f, threshold, true, 1, 0, limit, false, ak);
    }
    CHECK(tracker.Summary().ticksUntilAccurate == kHudTimingUnknown);

    // AT LIMIT by speed, accurate by the record: no AT LIMIT for a shot with a record.
    HudShotTracker crouching;
    HudShotGame clean = Fired(*row, 0, 0.f);
    for (int tick = 0; tick < 100; tick++) {
        crouching.Update(tick, threshold, threshold, true, 1, 0, limit, false, ak);
    }
    crouching.Update(100, threshold, threshold, true, 1, 1, limit, false, ak, &clean);
    CHECK(crouching.Summary().verdict == HudShotVerdict::Accurate);
    CHECK(crouching.Summary().ticksAccurateBefore == -1);  // never under the line by speed: not known how long
    HudFormatShotTiming(crouching.Summary(), kTick, text, sizeof(text));
    CHECK(std::string(text).empty());
    // And moving by the record at a speed the speed rule calls accurate.
    HudShotGame term = clean;
    term.verdict = HudShotVerdict::Moving;
    crouching.Update(200, 10.f, threshold, true, 1, 1, limit, false, ak, &term);
    CHECK(crouching.Summary().verdict == HudShotVerdict::Moving);
    // Not judged by the record (a landing tick without Extra): the speed rule's.
    HudShotGame speed = clean;
    speed.isJudged = false;
    crouching.Update(300, threshold, threshold, true, 1, 1, limit, false, ak, &speed);
    CHECK(crouching.Summary().verdict == HudShotVerdict::Borderline);
    CHECK_FALSE(crouching.Summary().isFromRecord);
}

TEST_CASE("Timing text: what put the fresh penalty on a recovering shot") {
    HudShotSummary s;
    s.hasShot = true;
    s.verdict = HudShotVerdict::Recovering;
    s.freshCause = HudFreshCause::Drew;
    s.freshTicks = 2;
    char text[48];
    HudFormatShotTiming(s, kTick, text, sizeof(text));
    CHECK(std::string(text) == "drew 31 ms before");
    s.freshCause = HudFreshCause::Scoped;
    s.freshTicks = 0;
    HudFormatShotTiming(s, kTick, text, sizeof(text));
    CHECK(std::string(text) == "scoped just before");
    s.freshCause = HudFreshCause::Landed;
    s.freshTicks = 64;
    HudFormatShotTiming(s, kTick, text, sizeof(text));
    CHECK(std::string(text) == "landed 1.0 s before");
    s.freshCause = HudFreshCause::None;
    HudFormatShotTiming(s, kTick, text, sizeof(text));
    CHECK(std::string(text).empty());
    // A cause Rule F can't tell (finding 51): no text.
    s.freshCause = HudFreshCause::Unknown;
    s.freshTicks = -1;
    HudFormatShotTiming(s, kTick, text, sizeof(text));
    CHECK(std::string(text).empty());
    CHECK(std::string(HudFreshCauseName(HudFreshCause::Unknown)) == "unknown");
    CHECK(std::string(HudShotVerdictName(HudShotVerdict::Recovering)) == "recovering");
    CHECK(std::string(HudFreshCauseName(HudFreshCause::Landed)) == "landing");
    CHECK(std::string(HudFreshCauseVerb(HudFreshCause::Landed)) == "landed");
    CHECK(HudIsBadShot(HudShotVerdict::Recovering));
    CHECK_FALSE(HudIsBadShot(HudShotVerdict::Accurate));
}

TEST_CASE("Tally: a recovering first shot counts, and not as accurate") {
    HudFirstShotTally tally;
    for (int tick = 0; tick <= 400; tick++) {
        tally.Watch(tick, 1);
    }
    tally.Record(1, 100, 1, HudShotVerdict::Accurate, true, HudBurstStart::Starts, 33);
    tally.Record(1, 200, 1, HudShotVerdict::Recovering, true, HudBurstStart::Starts, 33);
    tally.Record(1, 300, 1, HudShotVerdict::Borderline, true, HudBurstStart::Starts, 33);
    HudFirstShotCounts counts = tally.Count(1, 400, 1, false);
    CHECK(counts.roundTotal == 2);
    CHECK(counts.roundAccurate == 1);
    CHECK(counts.recentCount == 3);
    CHECK(counts.recent[1] == HudShotVerdict::Recovering);
}

namespace {

HudFileRecord Ak(float speed, int ground = 1, int shots = 0, uint16_t pawn = 104) {
    HudFileRecord r;
    r.isPresent = true;
    r.isAlive = true;
    r.hasVelocity = true;
    r.hasButtons = true;
    r.vx = speed;
    r.itemDef = 7;
    r.pawnIndex = pawn;
    r.isOnGround = ground;
    r.isScoped = 0;
    r.weaponMode = 0;
    r.isCrouched = 0;
    r.shots = shots;
    return r;
}

TestShot Shot(uint32_t player, int tick, float inaccuracy, float before, float after, uint16_t flags = 0) {
    TestShot s = {player, tick, 7, flags, {}};
    float nan = std::nanf("");
    for (float& v : s.values) {
        v = nan;
    }
    s.values[0] = inaccuracy;
    s.values[1] = 0.0006f;
    s.values[2] = 0.f;
    s.values[5] = before;
    s.values[6] = after;
    return s;
}

}  // namespace

TEST_CASE("History file v5: the shot table read whole; versions before it and files without it still read") {
    const float nan = std::nanf("");
    std::vector<TestPlayer> players = {{76561197960690195ULL, 3, "", {}}, {0, 7, "", {}}};
    for (int t = 0; t < 40; t++) {
        players[0].records.push_back(Ak(0.f, 1, t == 10 ? 1 : 0));
        players[1].records.push_back(Ak(0.f, 1, t == 10 || t == 20 ? 1 : 0, 200));
    }
    std::vector<TestShot> shots = {Shot(0, 1010, 0.00641f, 0.00641f, 0.01421f, 4), Shot(1, 1010, 0.2f, 0.1f, nan, 1),
                                   Shot(1, 1020, 0.05f, 0.05f, 0.06f, 2)};
    // A hit punch on the tick before, its base 0.42 ticks before the attack, and the same on the shot tick.
    const float punch[4] = {-3.5f, 0.f, 0.f, 0.42f};
    for (int i = 0; i < 4; i++) {
        shots[0].values[7 + i] = punch[i];
        shots[0].values[11 + i] = punch[i];
    }
    shots[1].values[2] = 1.5f;  // the weapon's recoil index on the tick before
    shots[1].values[3] = 0.1f;  // Extra
    shots[1].values[4] = 0.f;
    std::string path = WriteTestFile("hud_test_v5.hudhist", TestFileBytes(1000, 40, players, shots, {}, 5));
    HudHistoryFile file;
    std::string error;
    REQUIRE(file.Open(path.c_str(), &error));
    CHECK(file.Version() == 5u);
    REQUIRE(file.HasShotTable());
    REQUIRE(file.Shots().size() == 3);
    int count = 0;
    const HudFileShot* shot = file.ShotAt(0, 1010, &count);
    REQUIRE(shot != nullptr);
    CHECK(count == 1);
    CHECK(shot->itemDef == 7);
    CHECK(shot->record.inaccuracy == 0.00641f);
    CHECK_FALSE(shot->record.hasExtra);
    CHECK(shot->hasPenaltyBefore);
    CHECK(shot->penaltyAfter == 0.01421f);
    CHECK(shot->hasRecoilIndexBefore);
    CHECK(shot->recoilIndexBefore == 0.f);
    CHECK(shot->hasPunchBefore);
    CHECK(shot->punchBefore.angle[0] == -3.5f);
    CHECK(shot->punchBefore.ticksSinceBase == 0.42f);
    const HudFileShot* other = file.ShotAt(1, 1010);
    REQUIRE(other != nullptr);
    CHECK(other->record.hasExtra);
    CHECK(other->record.inaccuracyMove == 0.1f);
    CHECK_FALSE(other->hasPenaltyAfter);  // NaN: unknown
    CHECK(other->hasRecoilIndexBefore);
    CHECK(other->recoilIndexBefore == 1.5f);
    CHECK_FALSE(other->hasPunchBefore);
    CHECK(file.ShotAt(1, 1020)->isShooterDying);
    CHECK(file.ShotAt(1, 1020)->record.mode == 0);
    CHECK(file.ShotAt(1, 1010)->record.mode == 0);
    CHECK(file.ShotAt(0, 1010)->record.mode == 1);  // flag bit 2: the record's mode is 1
    CHECK(file.ShotAt(0, 1010)->hitsEnemy == -1);   // bit 3 is version 7's: unknown before
    CHECK(file.ShotAt(0, 1020) == nullptr);
    CHECK(file.ShotAt(1, 1011) == nullptr);
    file.Close();

    // Cut short in the table: refused, like a file cut short in its records.
    std::vector<uint8_t> bytes = TestFileBytes(1000, 40, players, shots, {}, 5);
    bytes.resize(bytes.size() - 1);
    path = WriteTestFile("hud_test_v5_cut.hudhist", bytes);
    CHECK_FALSE(file.Open(path.c_str(), &error));
    CHECK(error == "cut short in its shot table");
    // A shot outside the file's ticks or players: refused.
    std::vector<TestShot> outside = shots;
    outside[2].tick = 2000;
    path = WriteTestFile("hud_test_v5_out.hudhist", TestFileBytes(1000, 40, players, outside, {}, 5));
    CHECK_FALSE(file.Open(path.c_str(), &error));
    CHECK(error == "shot table out of range");
    // Version 5 without the table's flag (a demo without records): no table. Version 4: none either.
    path = WriteTestFile("hud_test_v5_none.hudhist", TestFileBytes(1000, 40, players, {}, {}, 5));
    REQUIRE(file.Open(path.c_str(), &error));
    CHECK_FALSE(file.HasShotTable());
    path = WriteTestFile("hud_test_v4.hudhist", TestFileBytes(1000, 40, players, {}, {}, 4));
    REQUIRE(file.Open(path.c_str(), &error));
    CHECK(file.Version() == 4u);
    CHECK_FALSE(file.HasShotTable());
    CHECK(file.ShotAt(0, 1010) == nullptr);
    file.Close();
    for (const char* name : {"hud_test_v5.hudhist", "hud_test_v5_cut.hudhist", "hud_test_v5_out.hudhist",
                             "hud_test_v5_none.hudhist", "hud_test_v4.hudhist"}) {
        std::remove((std::string(getenv("TEMP") != nullptr ? getenv("TEMP") : ".") + "/" + name).c_str());
    }
}

TEST_CASE("File shot: the facts from the table and the records of the shot's tick and the one before") {
    HudFileShot shot;
    shot.itemDef = 9;
    shot.record = WithExtra(Record(0.00350780878f, 0.0002f, 0.f), 0.f, 0.f);
    shot.hasPenaltyBefore = true;
    shot.penaltyBefore = 0.00350780878f;
    HudFileRecord before;
    before.isPresent = true;
    before.isAlive = true;
    before.itemDef = 9;
    before.isOnGround = 1;
    before.isScoped = 1;
    before.weaponMode = 1;
    before.isCrouched = 0;
    HudFileRecord at = before;
    at.isScoped = 0;  // the AWP dropped its scope on the tick it fired
    at.weaponMode = 0;
    HudShotGame game = HudJudgeFileShot(shot, at, &before, kTick);
    CHECK(game.isJudged);
    CHECK(game.verdict == HudShotVerdict::Accurate);
    CHECK(game.modeIndex == 1);  // the tick before's: scoped
    CHECK(game.base == FindHudWeapon(9)->inaccuracy.stand[1]);

    // A shot on the tick its shooter died: the death cleared the ground flag of that tick, the tick before's counts.
    shot.isShooterDying = true;
    at.isOnGround = 0;
    at.isAlive = false;
    game = HudJudgeFileShot(shot, at, &before, kTick);
    CHECK(game.verdict == HudShotVerdict::Accurate);
    shot.isShooterDying = false;
    game = HudJudgeFileShot(shot, at, &before, kTick);
    CHECK(game.verdict == HudShotVerdict::InAir);

    // The shot tick's punch, the same as the tick before's: one state; another: both, the smaller offset.
    shot.isShooterDying = false;
    at.isOnGround = 1;
    shot.hasPunchBefore = true;
    shot.punchBefore.angle[0] = -3.0175898f;
    shot.punchBefore.ticksSinceBase = 2.509556f;
    shot.hasPunchAfter = true;
    shot.punchAfter = shot.punchBefore;
    game = HudJudgeFileShot(shot, at, &before, kTick);
    CHECK(game.punchDegrees == doctest::Approx(3.160522).epsilon(1e-5));
    shot.punchAfter.angle[0] = -36.917f;
    shot.punchAfter.ticksSinceBase = -1.490444f;
    game = HudJudgeFileShot(shot, at, &before, kTick);
    CHECK(game.punchDegrees == doctest::Approx(3.160522).epsilon(1e-5));
    shot.hasPunchBefore = false;
    game = HudJudgeFileShot(shot, at, &before, kTick);
    CHECK(game.punchDegrees == doctest::Approx(2.0 * 36.917).epsilon(1e-5));
}

TEST_CASE("Shot index and restore with the shot table: the game's verdicts, RECOVERING, death-tick shots") {
    // One player, AK-47: in the air until 1049, landed on 1050, standing still. A shot on 1060 with a fresh landing
    // penalty (the record: no term; the penalty 0.1 over the base): RECOVERING. A crouch-walking shot on 1200 right at
    // the limit, which the record calls accurate. A shot on 1400 on the tick the shooter died, accurate by its record.
    const float nan = std::nanf("");
    float threshold = GetHudAccuracyThreshold(215.f);
    std::vector<TestPlayer> players = {{76561197960690195ULL, 3, "", {}}};
    std::vector<TestShot> shots;
    const int first = 1000;
    for (int t = first; t < first + 500; t++) {
        HudFileRecord r = Ak(t < 1050 ? 240.f : t >= 1150 && t <= 1200 ? threshold : 0.f, t < 1050 ? 0 : 1);
        if (t == 1060 || t == 1200 || t == 1400) {
            r.shots = 1;
        }
        if (t >= 1150 && t <= 1200) {
            r.isCrouched = 1;
        }
        if (t >= 1400) {
            r.isAlive = false;  // died on 1400, after the shot
            r.vx = 250.f;       // what a dead pawn's fields may hold: the tick before's count
            r.isOnGround = 0;
        }
        players[0].records.push_back(r);
    }
    shots.push_back(Shot(0, 1060, 0.10641f, 0.10641f, 0.11421f));
    shots.push_back(Shot(0, 1200, 0.00481f, 0.00481f, 0.01261f));
    TestShot dying = Shot(0, 1400, 0.00641f, 0.00641f, nan, 2);
    shots.push_back(dying);
    std::string path = WriteTestFile("hud_test_v5_index.hudhist", TestFileBytes(first, 500, players, shots, {}, 5));
    HudHistoryFile file;
    std::string error;
    REQUIRE(file.Open(path.c_str(), &error));
    std::vector<HudIndexedBurst> bursts;
    REQUIRE(HudIndexBursts(file, 0, &bursts));
    REQUIRE(bursts.size() == 3);
    CHECK(bursts[0].tick == 1060);
    CHECK(bursts[0].verdict == HudShotVerdict::Recovering);
    CHECK(bursts[0].isFromRecord);
    CHECK(bursts[0].freshCause == HudFreshCause::Landed);
    CHECK(bursts[0].freshTicks == 10);
    CHECK(bursts[1].tick == 1200);
    CHECK(bursts[1].verdict == HudShotVerdict::Accurate);  // AT LIMIT by speed, accurate by the record
    CHECK(bursts[2].tick == 1400);
    CHECK(bursts[2].verdict == HudShotVerdict::Accurate);
    CHECK(bursts[2].speed == 0.f);

    // A seek to 1100 rebuilds the shot row from the file the same way (file tick = demo tick here).
    HudRestoreRequest request;
    request.tick = 1100;
    request.player = 76561197960690195ULL;
    request.pawnIndex = 104;
    request.file = &file;
    HudSpeedHistory history;
    HudShotTracker tracker;
    HudRestoreResult result = HudRestoreGraph(request, &history, &tracker);
    CHECK(result.fileTicks == 100);
    REQUIRE(tracker.Summary().hasShot);
    CHECK(tracker.Summary().tick == 1060);
    CHECK(tracker.Summary().verdict == HudShotVerdict::Recovering);
    CHECK(tracker.Summary().freshTicks == 10);
    file.Close();
    std::remove((std::string(getenv("TEMP") != nullptr ? getenv("TEMP") : ".") + "/hud_test_v5_index.hudhist").c_str());

    // The same file as version 4 (no table): the speed rule, no RECOVERING, AT LIMIT for the crouch-walking shot, and
    // no death-tick shot.
    path = WriteTestFile("hud_test_v4_index.hudhist", TestFileBytes(first, 500, players, {}, {}, 4));
    REQUIRE(file.Open(path.c_str(), &error));
    REQUIRE(HudIndexBursts(file, 0, &bursts));
    REQUIRE(bursts.size() == 2);
    CHECK(bursts[0].verdict == HudShotVerdict::Accurate);
    CHECK(bursts[1].verdict == HudShotVerdict::Borderline);
    file.Close();
    std::remove((std::string(getenv("TEMP") != nullptr ? getenv("TEMP") : ".") + "/hud_test_v4_index.hudhist").c_str());
}

TEST_CASE("Retained calls: the game's answer goes with a live tick's shots, so a seek back replays the same verdict") {
    HudTickRecord record;
    HudTrackerCall update;
    update.kind = HudTrackerCallKind::Update;
    update.tick = 500;
    update.hasThreshold = true;
    update.threshold = 73.1f;
    update.isOnGround = 1;
    update.shots = 1;
    update.shotLimit = {true, 73.1f};
    update.recovery.itemDef = 7;
    update.hasGame = true;
    update.game = Fired(*FindHudWeapon(7), 0, 0.f);
    update.game.verdict = HudShotVerdict::Moving;
    HudRecordCall(&record, update);
    HudShotTracker tracker;
    HudSpeedHistory history;
    HudReplayRecord(record, &history, &tracker);
    CHECK(tracker.Summary().verdict == HudShotVerdict::Moving);  // the speed (0) says accurate, the record moving
    CHECK(tracker.Summary().isFromRecord);
}

TEST_CASE("Record-only shots: a shot on the tick its shooter died, which no magazine showed") {
    // MM_1 recv 16120: an AK-47 shot on the tick its shooter (pawn 480) died: the weapon went with the death, so the
    // magazine never showed it; only the record has it (record tick 18087, the shot shows on 18088).
    HudFireBulletsStore store;
    HudFireBullets record;
    record.player = 1933792;  // pawn 480
    record.tick = 18087;
    record.itemDef = 7;
    record.values = WithExtra(Record(0.0154979583f, 0.0006f, 10.f), 0.f, 0.f);
    record.values.mode = 0;
    store.SetWatchedFrom(18000);
    store.Add(record);
    std::vector<HudFireBullets> out;
    store.TakeRecordOnlyShots(18087 + kHudRecordOnlyDelayTicks - 1, &out);
    CHECK(out.empty());  // not yet: a magazine shot may still claim it
    store.TakeRecordOnlyShots(18087 + kHudRecordOnlyDelayTicks, &out);
    REQUIRE(out.size() == 1);
    CHECK(out[0].tick == 18087);
    store.TakeRecordOnlyShots(18200, &out);
    CHECK(out.empty());  // handed out once

    // Its facts: the tick before's ground, stance (crouched, m_fFlags 65667) and speed; the dead pawn's tick isn't
    // read.
    HudGameTicks ticks;
    HudGameTick before;
    before.tick = 18087;
    before.isOnGround = 1;
    before.isCrouched = 1;
    before.itemDef = 7;
    before.modeIndex = 0;
    before.hasPenalty = true;
    before.penalty = 0.0154979583f;
    before.hasRecoilIndex = true;
    before.recoilIndex = 10.f;
    before.hasSpeed = true;
    before.speed = 12.5f;
    HudGameTick earlier = before;
    earlier.tick = 18086;
    ticks.Note(earlier);
    ticks.Note(before);
    const HudWeaponSpeed* ak = FindHudWeapon(7);
    HudShotFacts facts;
    float speed = 0.f;
    int shotTick = HudRecordOnlyFacts(ticks, out.empty() ? record : out[0], ak, true, &facts, &speed);
    CHECK(shotTick == 18088);
    CHECK(facts.hasRecord);
    CHECK(facts.isOnGround == 1);
    CHECK(facts.wasOnGround == 1);
    CHECK(facts.isCrouched == 1);
    CHECK(facts.hasPenaltyBefore);
    CHECK(speed == 12.5f);
    HudShotGame game = HudJudgeShot(facts, kTick);
    CHECK(game.isJudged);
    CHECK(game.verdict == HudShotVerdict::Accurate);  // Extra: no movement term
    // Alive (not the death tick), the shot tick's own state: here not read, so unknown.
    HudRecordOnlyFacts(ticks, record, ak, false, &facts, &speed);
    CHECK(facts.isOnGround == -1);
    CHECK(speed == -1.f);
}

TEST_CASE("Record-only shots: a Glock burst's second and third bullets; the first is the magazine's") {
    // faceit1 recv 85982: a burst of three, records on ticks 92967, 92970 and 92973 (pawn 190). The magazine showed
    // the first (m_fLastShotTime 1452.61279, tick 92968); it doesn't move m_fLastShotTime for the other two.
    HudFireBulletsStore store;
    store.SetWatchedFrom(92900);
    for (int tick : {92967, 92970, 92973}) {
        HudFireBullets r;
        r.player = 190 + 7 * 16384;  // pawn 190, any serial
        r.tick = tick;
        r.itemDef = 4;
        r.mode = 1;
        r.values.mode = 1;
        store.Add(r);
    }
    CHECK(HudShotTickFromTime(1452.61279f, kTick) == 92968);
    store.NoteDetected(190, 92968, 92968);
    std::vector<HudFireBullets> out;
    store.TakeRecordOnlyShots(92990, &out);
    REQUIRE(out.size() == 2);
    CHECK(out[0].tick == 92970);
    CHECK(out[1].tick == 92973);

    // At fast playback one update can bring the whole burst: the magazine shows three shots on the ticks they can be
    // on, and they claim all three records.
    HudFireBulletsStore fast;
    fast.SetWatchedFrom(92900);
    for (int tick : {92967, 92970, 92973}) {
        HudFireBullets r;
        r.player = 190;
        r.tick = tick;
        r.itemDef = 4;
        fast.Add(r);
    }
    fast.NoteDetected(190, 92966, 92974);
    fast.TakeRecordOnlyShots(93000, &out);
    CHECK(out.empty());
    // Another pawn's shot claims nothing of this one's.
    HudFireBulletsStore other;
    other.SetWatchedFrom(0);
    HudFireBullets r;
    r.player = 190;
    r.tick = 500;
    r.itemDef = 4;
    other.Add(r);
    other.NoteDetected(191, 490, 510);
    other.TakeRecordOnlyShots(600, &out);
    CHECK(out.size() == 1);
}

TEST_CASE("Record-only shots: not from a stretch that wasn't watched, and again when a seek plays it again") {
    HudFireBulletsStore store;
    HudFireBullets r;
    r.player = 300;
    r.tick = 1000;
    r.itemDef = 7;
    // Fast-forwarding through it (a seek): nothing is watched until the first update played after it.
    store.Add(r);
    std::vector<HudFireBullets> out;
    store.TakeRecordOnlyShots(1100, &out);
    CHECK(out.empty());
    store.SetWatchedFrom(1050);
    HudFireBullets later = r;
    later.tick = 1060;
    store.Add(later);
    HudFireBullets before = r;
    before.tick = 1040;  // arrived after the seek, but from before where it landed
    store.Add(before);
    store.TakeRecordOnlyShots(1100, &out);
    REQUIRE(out.size() == 1);
    CHECK(out[0].tick == 1060);
    // A seek back plays the stretch again: the same record comes again and is a shot again (the tally counts it
    // once, as any shot seen twice).
    store.SetWatchedFrom(1055);
    store.Add(later);
    store.TakeRecordOnlyShots(1100, &out);
    REQUIRE(out.size() == 1);
    CHECK(out[0].tick == 1060);
    // A record of the older HLTV demos (tick 0) is never one.
    HudFireBullets old = r;
    old.tick = 0;
    store.SetWatchedFrom(-100);
    store.Add(old);
    store.TakeRecordOnlyShots(1100, &out);
    CHECK(out.empty());
}

namespace {

// The shooter's ticks kept around a shot on shotTick: the hit punch (angle, base tick in half ticks) on both, the own
// recoil's base written by the shot on the shot tick (recoilBase in half ticks, and its interpolation amount).
HudGameTicks PunchTicks(int shotTick, uint16_t item, int mode, float penalty, const float angle[3], int punchBase,
                        int recoilBase, float recoilInterp) {
    HudGameTicks ticks;
    for (int t = shotTick - 2; t <= shotTick; t++) {
        HudGameTick s;
        s.tick = t;
        s.isOnGround = 1;
        s.isCrouched = 1;
        s.itemDef = item;
        s.modeIndex = (int8_t)mode;
        s.hasPenalty = true;
        s.penalty = penalty;
        s.hasRecoilIndex = true;
        s.hasSpeed = true;
        s.hasPunch = true;
        memcpy(s.punchAngle, angle, sizeof(s.punchAngle));
        s.punchBaseTick = punchBase;
        s.recoilBaseTick = t == shotTick ? recoilBase : recoilBase - 20;
        s.recoilBaseInterp = recoilInterp;
        ticks.Note(s);
    }
    return ticks;
}

}  // namespace

TEST_CASE("Live shot facts: the history file's entry first, its punch times written from the demo") {
    // FURIA vs NaVi Cache recv 6047: FalleN's USP-S shot 3.47 ticks after an unhelmeted head hit (-36 pitch, 27 roll,
    // base tick 100964). In game with TrueView the spectated player's networked m_predictableBaseTick read 1.5 ticks
    // early (100967 against the demo's 100970): the punch came out 55.46 degrees, the demo's 45.34.
    const float head[3] = {-36.f, 0.f, 27.f};
    const int shotTick = 50485;  // simulation numbering; the record's tick 50484
    HudGameTicks ticks = PunchTicks(shotTick, 61, 1, 0.00530795194f, head, 100964, 100967, 0.97249496f);
    HudFireBullets record;
    record.player = 189;
    record.tick = 50484;
    record.itemDef = 61;
    record.mode = 1;
    record.values = Record(0.00530795194f, 0.0015f, 0.180772483f);
    record.values.mode = 1;
    HudLiveShot shot;
    shot.ticks = &ticks;
    shot.shotTick = shotTick;
    shot.weapon = &kUsp;
    shot.record = &record;
    HudLiveJudgement live = HudJudgeLiveShot(shot, kTick);
    CHECK(live.source == HudFactsSource::Live);
    CHECK(live.game.punchDegrees == doctest::Approx(55.46).epsilon(2e-4));

    // With the history file lined up: its entry, the shot's punch 3.4725 ticks after its base on both ticks.
    const float nan = std::nanf("");
    std::vector<TestPlayer> players = {{76561197991272318ULL, 5, "", {}}};
    for (int t = 6000; t < 6100; t++) {
        HudFileRecord r = Ak(0.f, 1, t == 6047 ? 1 : 0, 189);
        r.itemDef = 61;
        r.weaponMode = 1;
        r.isCrouched = 1;
        players[0].records.push_back(r);
    }
    TestShot entry = {0, 6047, 61, 4, {}};  // flag bit 2: the record's mode is 1
    const float values[17] = {
        0.00530795194f, 0.0015f,     0.180772483f, nan, nan,  0.00530795194f, 0.0510767028f, -36.f, 0.f,
        27.f,           3.47249496f, -36.f,        0.f, 27.f, 3.47249496f,    nan,           nan};
    memcpy(entry.values, values, sizeof(values));
    std::string path = WriteTestFile("hud_test_live_file.hudhist", TestFileBytes(6000, 100, players, {entry}, {}, 5));
    HudHistoryFile file;
    std::string error;
    REQUIRE(file.Open(path.c_str(), &error));
    shot.file = &file;
    shot.fileRow = 0;
    shot.fileOffset = 6047 - shotTick;
    HudLiveJudgement exact = HudJudgeLiveShot(shot, kTick);
    CHECK(exact.source == HudFactsSource::File);
    CHECK(exact.game.isJudged);
    CHECK(exact.game.verdict == HudShotVerdict::Accurate);
    CHECK(exact.game.punchDegrees == doctest::Approx(45.34).epsilon(2e-4));
    CHECK(exact.game.isPunched);
    CHECK(exact.isOnGround == 1);
    CHECK(exact.speed == 0.f);
    // Another gun's entry isn't this shot's: the ticks kept again.
    shot.weapon = &kGlock;
    CHECK(HudJudgeLiveShot(shot, kTick).source == HudFactsSource::Live);
    // The HUD's shot tick a tick off the file's (a time exactly on a tick): still found.
    shot.weapon = &kUsp;
    shot.fileOffset = 6047 - shotTick + 1;
    CHECK(HudJudgeLiveShot(shot, kTick).source == HudFactsSource::File);
    file.Close();
    std::remove(path.c_str());
}

TEST_CASE("Live shot facts: Extra's attack time for the punch when there's no file") {
    // MM_2 recv 63207: fyǒ's AK-47 shot 1.77 ticks after a body hit's -0.482 degrees (base 129704): gone below 1/32 by
    // then, 0. In game the spectated player's m_predictableBaseTick read a tick early (129706 for 129708): 0.454
    // degrees. Extra's attack tick and fraction (64853 + 0.766) are the demo's.
    const float body[3] = {-0.48188055f, 0.f, 0.f};
    const int shotTick = 64854;
    HudGameTicks ticks = PunchTicks(shotTick, 7, 0, 0.0149926543f, body, 129704, 129706, 0.266319036f);
    HudFireBullets record;
    record.player = 480;
    record.tick = 64853;
    record.itemDef = 7;
    record.values = WithExtra(Record(0.0149926543f, 0.0006f, 1.f), 0.f, 0.f);
    record.values.mode = 0;
    record.attackTick = 64853;
    record.attackFrac = 0.766319096f;
    HudLiveShot shot;
    shot.ticks = &ticks;
    shot.shotTick = shotTick;
    shot.weapon = FindHudWeapon(7);
    shot.record = &record;
    HudLiveJudgement extra = HudJudgeLiveShot(shot, kTick);
    CHECK(extra.source == HudFactsSource::Extra);
    CHECK(extra.game.hasPunch);
    CHECK(extra.game.punchDegrees == 0.f);
    CHECK_FALSE(extra.game.isPunched);
    // Without Extra (FACEIT and HLTV demos), the ticks kept: TrueView's early base gives 0.454.
    record.values.hasExtra = false;
    HudLiveJudgement live = HudJudgeLiveShot(shot, kTick);
    CHECK(live.source == HudFactsSource::Live);
    CHECK(live.game.punchDegrees == doctest::Approx(0.4542).epsilon(1e-3));
    // As the demo has it (129708), the ticks kept agree with Extra.
    HudGameTicks demo = PunchTicks(shotTick, 7, 0, 0.0149926543f, body, 129704, 129708, 0.266319036f);
    shot.ticks = &demo;
    CHECK(HudJudgeLiveShot(shot, kTick).game.punchDegrees == 0.f);
    CHECK(std::string(HudFactsSourceName(HudFactsSource::File)) == "file");
    CHECK(std::string(HudFactsSourceName(HudFactsSource::Extra)) == "extra");
    CHECK(std::string(HudFactsSourceName(HudFactsSource::Live)) == "live");
}

TEST_CASE("Live shot facts: CS2 1.41.9.6 holds the punch base ticks in whole ticks (finding 52)") {
    // FACEIT de_anubis 126148: ROISSA's Deagle shot a tick after a chest hit's -1.84 degrees, as read in game: hit base
    // 135908, the shot's own recoil base 135909 + 0.5 (the demo file: 271816 and 271818). The bullet left 2.705 degrees
    // off the eye (FireBullets pitch -4.11278, eye -1.40764); read as half ticks it came out 3.18.
    const float chest[3] = {-1.841521f, 0.f, 0.f};
    const int shotTick = 135909;
    HudGameTicks ticks = PunchTicks(shotTick, 1, 0, 0.0042f, chest, 135908, 135909, 0.5f);
    CHECK(HudPunchBaseUnit(ticks.At(shotTick)) == 1);
    HudFireBullets record;
    record.player = 894;
    record.tick = 135908;
    record.itemDef = 1;
    record.values = Record(0.0042f, 0.002f, 0.f);
    HudLiveShot shot;
    shot.ticks = &ticks;
    shot.shotTick = shotTick;
    shot.weapon = FindHudWeapon(1);
    shot.record = &record;
    HudLiveJudgement faceit = HudJudgeLiveShot(shot, kTick);
    CHECK(faceit.source == HudFactsSource::Live);
    CHECK(faceit.game.punchDegrees == doctest::Approx(2.7048).epsilon(1e-4));
    CHECK(faceit.game.isPunched);
    REQUIRE(faceit.game.hasPunchTimes);
    CHECK((faceit.game.punchCleanTicks - faceit.game.punchShotTicks) * kHudPunchTickMs ==
          doctest::Approx(48.21).epsilon(1e-3));
    CHECK(faceit.game.punchGoneTicks * kHudPunchTickMs == doctest::Approx(73.31).epsilon(1e-3));

    // MM_2 86268: a USP-S shot 0.143 ticks after a -2.48 degree hit, as read in game: hit base 87915, recoil base
    // 87915 + 0.643. Extra's attack time 87915 + 0.143 and its own aim punch, -4.793, agree; read as half ticks the
    // punch was 0.
    const float hit[3] = {-2.479817f, 0.f, 0.f};
    HudGameTicks mm = PunchTicks(87915, 61, 1, 0.005699f, hit, 87915, 87915, 0.643115f);
    HudFireBullets mmRecord;
    mmRecord.player = 468;
    mmRecord.tick = 87914;
    mmRecord.itemDef = 61;
    mmRecord.mode = 1;
    mmRecord.values = WithExtra(Record(0.005699f, 0.0015f, 0.2143983f), 0.f, 0.f);
    mmRecord.values.mode = 1;
    mmRecord.attackTick = 87915;
    mmRecord.attackFrac = 0.14311485f;
    shot.ticks = &mm;
    shot.shotTick = 87915;
    shot.weapon = &kUsp;
    shot.record = &mmRecord;
    HudLiveJudgement extra = HudJudgeLiveShot(shot, kTick);
    CHECK(extra.source == HudFactsSource::Extra);
    CHECK(extra.game.punchDegrees == doctest::Approx(4.7931).epsilon(1e-4));
    CHECK(extra.game.isPunched);
    // Without Extra, the shot's own recoil base gives the same attack time.
    mmRecord.values.hasExtra = false;
    HudLiveJudgement live = HudJudgeLiveShot(shot, kTick);
    CHECK(live.source == HudFactsSource::Live);
    CHECK(live.game.punchDegrees == doctest::Approx(4.7931).epsilon(1e-4));

    // A recoil base in neither unit (three ticks off the shot's tick): the punch is unknown, with Extra too.
    HudGameTicks off = PunchTicks(87915, 61, 1, 0.005699f, hit, 87915, 87918, 0.643115f);
    CHECK(HudPunchBaseUnit(off.At(87915)) == 0);
    shot.ticks = &off;
    CHECK_FALSE(HudJudgeLiveShot(shot, kTick).game.hasPunch);
    mmRecord.values.hasExtra = true;
    CHECK_FALSE(HudJudgeLiveShot(shot, kTick).game.hasPunch);
    // A record-only shot on the tick its shooter died: no shot tick read to tell the unit by.
    shot.ticks = &mm;
    shot.isRecordOnly = true;
    shot.isShooterDying = true;
    CHECK_FALSE(HudJudgeLiveShot(shot, kTick).game.hasPunch);
    // Half ticks, as CS2 held them up to 1.41.9.5 and the demo files do: the same punch.
    HudGameTicks half = PunchTicks(87915, 61, 1, 0.005699f, hit, 2 * 87915, 2 * 87915 + 1, 0.143115f);
    CHECK(HudPunchBaseUnit(half.At(87915)) == kHudPunchStepsPerTick);
    // Up to tick 6 a base can fit either unit (8 on tick 6: 2 ticks on, or 4 half ticks back): unknown.
    HudGameTick early;
    early.hasPunch = true;
    early.tick = 6;
    early.recoilBaseTick = 8;
    CHECK(HudPunchBaseUnit(&early) == 0);
    early.tick = 7;
    early.recoilBaseTick = 14;
    CHECK(HudPunchBaseUnit(&early) == kHudPunchStepsPerTick);
    shot.ticks = &half;
    shot.isRecordOnly = false;
    shot.isShooterDying = false;
    mmRecord.values.hasExtra = false;
    CHECK(HudJudgeLiveShot(shot, kTick).game.punchDegrees == doctest::Approx(4.7931).epsilon(1e-4));
}
