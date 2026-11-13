#pragma once

#include <cstdint>

#include "hud_panel_model.h"
#include "hud_shots.h"
#include "hud_speed_history.h"
#include "hud_ticks.h"

enum class HudBadShotState : uint8_t { NoFile, NotReady, Ready };

enum class HudKillSheetState : uint8_t { Unavailable, Ready, Writing, Written, WrittenToAppData, AlreadyThere, Failed };

struct HudPanelFrame {
    bool hasPlayer = false;
    float speed = 0.f;
    bool showsThreshold = false;
    float maxSpeed = 0.f;
    float threshold = 0.f;
    bool isScoped = false;
    int isOnGround = 1;
    float velocityModifier = 1.f;
    float latencyTicks = -1.f;
    char weaponName[40] = {};
    bool hasInputData = false;
    uint64_t buttons = 0;
    HudSpeedHistory history;
    HudShotTracker shots;
    float tickInterval = kHudDefaultTickInterval;
    float previousSpeed = 0.f;
    float tickFraction = 1.f;
    char fieldsOff[64] = {};
    bool isLimitUnknown = false;
    bool areShotsOff = false;
    bool arePlayersUnreadable = false;
    bool isKillSteps = false;
    HudBadShotState badShotState = HudBadShotState::NoFile;
    int badShotCount = 0;
    int badShotPosition = 0;
    bool hasPreviousBadShot = false;
    bool hasNextBadShot = false;
    bool hasKillLine = false;
    char killLineLeft[24] = {};
    char killKiller[48] = {};
    char killVictim[48] = {};
    char killLineRight[64] = {};
    bool isVictimView = false;
    int landedShotTick = -1;
    HudKillSheetState killSheet = HudKillSheetState::Unavailable;
};

struct HudPanelReading {
    int tick = -1;
    float speed = 0.f;
    bool showsThreshold = false;
    float maxSpeed = 0.f;
    float threshold = 0.f;
    bool isScoped = false;
    const char* weaponClassName = nullptr;
    uint64_t buttons = 0;
    bool hasButtons = false;
    int isOnGround = -1;
    bool isHit = false;
    int hitPunchMs = -1;
    int hitImpactBack = 1;
    float velocityModifier = 1.f;
};

void HudShowReading(const HudPanelReading& reading, int* shownTick, HudPanelFrame* frame);

void HudPublishPanelFrame(const HudPanelFrame& frame);
