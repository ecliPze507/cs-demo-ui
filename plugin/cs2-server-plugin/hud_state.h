#pragma once

#include <cstddef>
#include <cstdint>

#include "hud_panel_model.h"
#include "hud_shots.h"
#include "hud_tally.h"
#include "hud_velocity.h"
#include "hud_weapon_types.h"

// What the HUD knows about the spectated player this frame. Filled on the game thread by HudOnFrameStart; the HUD
// panel (M3) and the CSV logger read it.
struct HudSnapshot {
    bool isValid = false;  // a demo plays and someone is spectated
    int tick = -1;
    bool isPaused = false;
    float timeScale = 1.f;
    bool isSkipping = false;

    uint64_t steamId = 0;
    int controllerIndex = 0;
    int pawnIndex = 0;
    bool isAlive = false;

    float position[3] = {};
    bool isNetworkPosition = false;  // position is the network origin (else the rendered origin)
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
    const char* weaponClassName = nullptr;  // from the table, or the entity's designer name
    bool isWeaponKnown = false;             // found in the generated table
    HudWeaponCategory weaponCategory = HudWeaponCategory::Other;
    int weaponMode = -1;
    int isScoped = -1;  // -1 unknown
    int modeIndex = 0;
    float maxSpeed = 0.f;
    float threshold = 0.f;
    bool showsThreshold = false;
    bool hasScopedSpeed = false;  // the weapon's scoped max speed differs from its unscoped one (AWP, SSG 08, AUG...)
    bool hasAccuracyPenalty = false;
    float accuracyPenalty = 0.f;
    bool hasVelocityModifier = false;
    float velocityModifier = 0.f;   // as the last network update left it, when it was for this pawn (hud_hits.h)
    int velocityModifierTick = -1;  // the tick of that reading's state (its simulation time), -1 unknown
    bool isHit = false;             // it dropped on this tick: the player was hit (HudHitDetector)

    uint64_t buttons = 0;
    bool hasButtons = false;  // buttons is real input, not a default 0 (see hud_keys.h)
    int keysTick = -1;        // the server tick whose keys buttons holds, -1 when the tick on screen isn't known

    int isOnGround = -1;     // m_hGroundEntity set; -1 unknown
    int isCrouched = -1;     // FL_DUCKING in m_fFlags, as the demo sent it; -1 unknown (hud_recovery.h)
    int shots = 0;           // shots seen since the previous frame (hud_shots.h)
    HudShotLimit shotLimit;  // what this tick's shots are judged by: the limit of the tick before (hud_shots.h)
    // And put in bursts by: the gun of the tick before, this tick's stance (HudRecoveryInput).
    HudRecoveryInput shotRecovery;
    uint16_t weaponItemDef = 0;  // the item definition index of the weapon's table row, 0 none: the burst rule's gun
    char shotList[128] = {};     // the shots the panel took this frame, "tick:verdict " each, for the logs (G15)
    // The shots the shot row took on this frame's tick, as it judged them (hud_game_shot.h): the verdict, whether the
    // game's record decided it, a recovering shot's cause, the punch mark.
    bool hasShotAdded = false;
    HudJudgedShot shotAdded;
    int shotCauseMs = -1;

    // What the panel shows after this frame, for the logs (filled by the panel update, measurement spec G3, G4).
    int burstTick = -1;  // the shot row's shot, the latest burst's first; -1 none
    HudShotVerdict burstVerdict = HudShotVerdict::Accurate;
    // Accurate: ticks it had been accurate (-1 since before tracking). Else: ticks until accurate, kHudTimingPending
    // or kHudKeptMoving.
    int timingTicks = -1;
    char timingText[48] = {};         // HudFormatShotTiming, as drawn
    bool isBurstStopFromHit = false;  // the shot row's accurate shot: the stop was a hit's ("tagged")
    float previousSpeed = 0.f;        // slow motion: the speed of the tick before
    float tickFraction = 1.f;         // and how far playback is from it to this tick (HudTickClock)
    float drawnSpeed = 0.f;           // HudDrawnSpeed: the number, word, distance and bar
    HudLiveState liveState = HudLiveState::NoPlayer;
    char distanceText[48] = {};
    // The game's round counter (m_nRoundStartCount), -1 unknown, and the first-shot counts shown (G12).
    int round = -1;
    HudFirstShotCounts firstShots;
};

// Game thread, after the frame hook's FRAME_START work (hud_frame_hook.cpp).
void HudOnFrameStart();

// Game thread, after FRAME_NET_UPDATE_POSTDATAUPDATE_END: notes the spectated player's weapon, ground state and shots
// as the demo sent them, before TrueView's prediction can change them (see hud_state.cpp).
void HudOnNetworkUpdate();

// Game thread, where the engine unserializes a demo's messages (net_messages.cpp): a CMsgTEFireBullets, as its protobuf
// bytes (hud_fire_bullets.h), kept for joining to the shot it records.
void HudOnFireBulletsMessage(const uint8_t* bytes, size_t size);

const HudSnapshot& GetHudSnapshot();

// Mouse handlers (buttons_overlay.cpp): land on the followed player's previous (-1) or next (1) bad shot in the whole
// demo (hud_shot_index.h), or on the shot at this demo tick (a click on the graph): played into from 1.5 s before, at
// 1x at most, and paused 0.5 s after. Done on the next frame, which has the shots and the tick on screen.
void HudRequestBadShotStep(int direction);
void HudRequestShotReplay(int demoTick);
// The kill line's views (hud_kills.h): replay the kill landed on through the victim's eyes, or the killer's again.
void HudRequestKillView(bool isVictim);
// The menu's "Write kill sheet": the sheet made when the demo was indexed, written where the launcher said
// (HUD_KILL_SHEET, next to the demo) on a thread of its own, never over one that's there (shared/kill_sheet.h).
void HudRequestKillSheet();
