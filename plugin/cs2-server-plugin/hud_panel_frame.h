#pragma once

#include <cstdint>

#include "hud_panel_model.h"
#include "hud_settings.h"
#include "hud_shots.h"
#include "hud_speed_history.h"
#include "hud_ticks.h"

enum class HudStepsState : uint8_t { NoFile, NotReady, Ready };

struct HudSteps {
    HudStepsState state = HudStepsState::NoFile;
    int count = 0;
    int position = 0;
    bool hasPrevious = false;
    bool hasNext = false;
};

struct HudPanelFrame {
    bool hasPlayer = false;
    bool isAlive = true;
    float speed = 0.f;
    bool showsThreshold = false;
    float maxSpeed = 0.f;
    float threshold = 0.f;
    bool isScoped = false;
    int isOnGround = 1;
    float velocityModifier = 1.f;
    float latencyTicks = -1.f;
    char weaponName[40] = {};
    bool hasButtons = false;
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
    HudSteps steps[kHudStepModeCount];
    bool hasKillLine = false;
    char killLineLeft[24] = {};
    char killerName[48] = {};
    char victimName[48] = {};
    char killLineRight[64] = {};
    // The victim's view of a gun kill: the killer's speed at the shot, and on the tick the victim's screen drew when
    // the victim made the command the server ran on the shot's tick (finding 69).
    bool hasSeenLine = false;
    bool isSeenKnown = false;
    float firedSpeed = 0.f;
    float seenSpeed = 0.f;
    float seenLatencyTicks = 0.f;
    bool hasKillerThreshold = false;
    float killerThreshold = 0.f;
    int landedShotTick = -1;
    bool isKillerPovReady = false;
    // In the other player's eyes after KILLER POV or a duel: the button takes the camera back to this player.
    bool isKillerPovBack = false;
    char homeName[48] = {};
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

struct HudGraphLimit {
    bool isShown = false;
    float threshold = 0.f;
    float maxSpeed = 0.f;
};

// The weapon's limit, or after a death the gun's while its ticks are on the graph.
HudGraphLimit HudGraphLimitOf(const HudPanelFrame& frame, int shownTicks);

void HudPublishPanelFrame(const HudPanelFrame& frame);
