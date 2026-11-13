#pragma once

#include <cstddef>
#include <cstdint>

#include "hud_panel_model.h"
#include "hud_shots.h"
#include "hud_tally.h"
#include "hud_velocity.h"
#include "hud_weapon_types.h"

struct HudSnapshot {
    bool isValid = false;
    int tick = -1;
    bool isPaused = false;
    float timeScale = 1.f;
    bool isSkipping = false;

    uint64_t steamId = 0;
    int controllerIndex = 0;
    int pawnIndex = 0;
    bool isAlive = false;

    float position[3] = {};
    bool isNetworkPosition = false;
    bool hasSimulationTime = false;
    float simulationTime = 0.f;
    int interpolationFrame = -1;

    bool hasServerVelocity = false;
    float serverVelocity[3] = {};
    bool hasClientVelocity = false;
    float clientVelocity[3] = {};
    bool hasAbsVelocity = false;
    float absVelocity[3] = {};
    HudVelocityResult velocity;

    int weaponDefinitionIndex = -1;
    const char* weaponClassName = nullptr;
    bool isWeaponKnown = false;
    HudWeaponCategory weaponCategory = HudWeaponCategory::Other;
    int weaponMode = -1;
    int isScoped = -1;
    int modeIndex = 0;
    float maxSpeed = 0.f;
    float threshold = 0.f;
    bool showsThreshold = false;
    bool hasScopedSpeed = false;
    bool hasAccuracyPenalty = false;
    float accuracyPenalty = 0.f;
    bool hasVelocityModifier = false;
    float velocityModifier = 0.f;
    int velocityModifierTick = -1;
    bool isHit = false;
    float shownModifier = 1.f;
    int hitPunchMs = -1;
    int hitImpactBack = 1;

    uint64_t buttons = 0;
    bool hasButtons = false;
    int keysTick = -1;
    // Of the tick the panel shows (hud_keys.h); -1 unknown.
    float latencyTicks = -1.f;
    bool isKeysTickOwn = false;
    int networkTick = -1;

    int isOnGround = -1;
    int isCrouched = -1;
    int shots = 0;
    HudShotLimit shotLimit;
    HudRecoveryInput shotRecovery;
    uint16_t weaponItemDef = 0;
    char shotList[128] = {};
    int shotsTaken = 0;
    bool isRepeatFrame = false;
    bool hasShotAdded = false;
    HudJudgedShot shotAdded;
    int shotCauseMs = -1;

    int burstTick = -1;
    HudShotVerdict burstVerdict = HudShotVerdict::Accurate;
    int timingTicks = -1;
    char timingText[48] = {};
    bool isBurstStopFromHit = false;
    float previousSpeed = 0.f;
    float tickFraction = 1.f;
    float drawnSpeed = 0.f;
    HudLiveState liveState = HudLiveState::NoPlayer;
    char distanceText[48] = {};
    int round = -1;
    HudFirstShotCounts firstShots;
    int playerTick = -1;
    int panelTick = -1;
    float panelSpeed = 0.f;
    float panelPreviousSpeed = 0.f;
    float panelFraction = 1.f;
    float panelModifier = 1.f;
    uint64_t panelButtons = 0;
    int panelOnGround = -1;
    int panelBurstTick = -1;
    HudShotVerdict panelBurstVerdict = HudShotVerdict::Accurate;
};

const HudSnapshot& GetHudSnapshot();
