#pragma once

#include <cstdint>

#include "hud_fire_bullets.h"
#include "hud_game_shot.h"
#include "hud_history_file.h"

enum class HudFactsSource : uint8_t {
    Live,
    Extra,
    File,
};
const char* HudFactsSourceName(HudFactsSource source);

struct HudLiveShot {
    const HudGameTicks* ticks = nullptr;
    int shotTick = -1;
    const HudWeaponSpeed* weapon = nullptr;
    const HudFireBullets* record = nullptr;
    bool isRecordOnly = false;
    bool isShooterDying = false;
    const HudHistoryFile* file = nullptr;
    int fileRow = -1;
    int fileOffset = 0;
};

struct HudLiveJudgement {
    HudShotGame game;
    HudFactsSource source = HudFactsSource::Live;
    float speed = -1.f;
    int isOnGround = -1;
};
HudLiveJudgement HudJudgeLiveShot(const HudLiveShot& shot, float tickInterval);
