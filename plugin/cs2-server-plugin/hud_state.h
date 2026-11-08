#pragma once

#include <cstddef>
#include <cstdint>

#include "hud_panel_model.h"
#include "hud_shots.h"
#include "hud_tally.h"
#include "hud_velocity.h"
#include "hud_weapon_types.h"

// What the HUD knows about the spectated player this frame. Filled on the game thread by HudOnFrameStart; the CSV
// logger and the review (hud_review.h) read it. The panel draws from its own frame (HudPanelFrame).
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
    float shownModifier = 1.f;      // the modifier on the tick shown (HudHitDetector::ModifierAt), 1 none or unknown
    int hitPunchMs = -1;            // a hit's aim punch time over its mark (HudHitPunchMsAt), -1 none or unknown

    uint64_t buttons = 0;
    bool hasButtons = false;     // buttons is real input, not a default 0 (see hud_keys.h)
    int keysTick = -1;           // the server tick whose keys buttons holds, -1 when the tick on screen isn't known
    bool isKeysTickOwn = false;  // keysTick is the spectated player's own simulation tick (nobody else counted)
    int networkTick = -1;        // the last network update's newest tick of the others alive, -1 none (finding 50)

    int isOnGround = -1;     // m_hGroundEntity set; -1 unknown
    int isCrouched = -1;     // FL_DUCKING in m_fFlags, as the demo sent it; -1 unknown (hud_recovery.h)
    int shots = 0;           // shots seen since the previous frame (hud_shots.h)
    HudShotLimit shotLimit;  // what this tick's shots are judged by: the limit of the tick before (hud_shots.h)
    // And put in bursts by: the gun of the tick before, this tick's stance (HudRecoveryInput).
    HudRecoveryInput shotRecovery;
    uint16_t weaponItemDef = 0;  // the item definition index of the weapon's table row, 0 none: the burst rule's gun
    char shotList[128] = {};     // the shots the panel took this frame, "tick:verdict " each, for the logs (G15)
    // How many of them are this tick's (shots above, with those a frame repeating the tick before held), and whether
    // this frame repeats the tick the panel showed last (it takes no shots then): the logs write what the panel took.
    int shotsTaken = 0;
    bool isRepeatFrame = false;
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
    // The game's round counter (m_nRoundStartCount), -1 unknown, and the first-shot counts (G12; hud-ticks.csv).
    int round = -1;
    HudFirstShotCounts firstShots;
    // The panel on the player's clock (hud_player_clock.h): their tick, numbered as keysTick (-1 unknown), and while
    // the panel follows the history file there (HudFileFollower), what it shows: its tick in the graph's numbering
    // (-1: the panel is live), the speed, keys and ground state of that tick and the shot row's burst.
    int playerTick = -1;
    int panelTick = -1;
    float panelSpeed = 0.f;
    float panelPreviousSpeed = 0.f;  // slow motion: the speed of its tick before, and how far it is from it
    float panelFraction = 1.f;
    float panelModifier = 1.f;  // TAGGED's modifier on its tick
    uint64_t panelButtons = 0;
    int panelOnGround = -1;
    int panelBurstTick = -1;
    HudShotVerdict panelBurstVerdict = HudShotVerdict::Accurate;
};

const HudSnapshot& GetHudSnapshot();
