#pragma once

#include <cstdint>

#include "hud_fire_bullets.h"
#include "hud_game_shot.h"
#include "hud_history_file.h"

// Where a live shot's facts came from (HudJudgeLiveShot), for the logs.
enum class HudFactsSource : uint8_t {
    Live,   // the shooter's ticks kept at the network updates (HudGameTicks)
    Extra,  // those, with the punch's attack time from the record's Extra
    File,   // the history file's shot table (version 5), written from the demo
};
// "live", "extra", "file".
const char* HudFactsSourceName(HudFactsSource source);

// One shot judged live: the shooter's ticks kept, the shot's tick (simulation numbering), its gun and record, and the
// history file's entry when the file is lined up (file tick = shotTick + fileOffset).
struct HudLiveShot {
    const HudGameTicks* ticks = nullptr;
    int shotTick = -1;
    const HudWeaponSpeed* weapon = nullptr;
    const HudFireBullets* record = nullptr;  // nullptr: none found
    bool isRecordOnly = false;               // only its record has it: on the record's tick + 1 (HudRecordOnlyFacts)
    bool isShooterDying = false;             // a record-only shot on the tick its shooter died
    const HudHistoryFile* file = nullptr;    // nullptr: none, not lined up, or without a shot table
    int fileRow = -1;
    int fileOffset = 0;
};

// Rules V and P for a live shot, from the best facts there are: (a) the history file's entry for it (its penalties,
// recoil index, record values and both punch states with their times, written from the demo, and the records of its
// tick and the one before: exactly what the shot index judges, HudJudgeFileShot); (b) else the ticks kept, with the
// punch's attack time from Extra's attack_tick_count + attack_tick_frac when the record has Extra: under TrueView the
// spectated player's networked m_predictableBaseTick can be whole half ticks off the demo's (in game, 5 Nov 2026:
// 1.0 and 1.5 ticks early); (c) else the ticks kept as they are. speed: the shooter's on the shot tick (the tick before
// for a death-tick shot), -1 unknown, and isOnGround, for the speed rule when the record doesn't decide.
struct HudLiveJudgement {
    HudShotGame game;
    HudFactsSource source = HudFactsSource::Live;
    float speed = -1.f;
    int isOnGround = -1;
};
HudLiveJudgement HudJudgeLiveShot(const HudLiveShot& shot, float tickInterval);
