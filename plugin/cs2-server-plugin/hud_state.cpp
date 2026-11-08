#include "hud_state.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "buttons_overlay.h"
#include "convars.h"
#include "entity2/entityidentity.h"
#include "entity_system.h"
#include "hud_contract.h"
#include "hud_convars.h"
#include "hud_csv.h"
#include "hud_dev.h"
#include "hud_events.h"
#include "hud_fields.h"
#include "hud_fire_bullets.h"
#include "hud_game_read.h"
#include "hud_game_shot.h"
#include "hud_history_file.h"
#include "hud_history_store.h"
#include "hud_hits.h"
#include "hud_keys.h"
#include "hud_live_shot.h"
#include "hud_memory_probe.h"
#include "hud_panel_frame.h"
#include "hud_panel_model.h"
#include "hud_playback.h"
#include "hud_player_clock.h"
#include "hud_player_key.h"
#include "hud_review.h"
#include "hud_shots.h"
#include "hud_speed_history.h"
#include "hud_tally.h"
#include "hud_ticks.h"
#include "hud_weapon.h"
#include "log.h"
#include "memory.h"
#include "player_controllers.h"
#include "plugin.h"
#include "schema.h"
#include "win_files.h"

static HudSnapshot snapshot;
static HudVelocityTracker velocityTracker;
static bool wasPlayingDemo = false;
static bool hasCheckedDefaultVisibility = false;
static int lastFrameTick = -1;
// CS2's pause and play quirks (hud_playback.h): the pause's tick step back, logged once per pause, and the speed
// its play button drops.
static HudPauseTick pauseTick;
static bool hasLoggedPauseStepBack = false;
static bool wasPausedLastFrame = false;
static HudResumeSpeed resumeSpeed;
static float tickInterval = kHudDefaultTickInterval;
// The server tick of the snapshot on screen this frame, -1 when unknown (see HudReadShownTick).
static int shownTick = -1;
// The newest tick of the players not spectated at the last network update, for the log (finding 50).
static int lastNetworkOtherTick = -1;
static HudPanelFrame panelFrame;
static HudTickClock tickClock;
static int panelTick = -1;
static uint64_t historySteamId = 0;
static int historyPawnIndex = 0;
static HudShotDetector shotDetector;
static HudShotTracker shotTracker;
static HudHitDetector hitDetector;
// Shots counted at network updates since the last frame start (HudOnNetworkUpdate).
static int pendingShots = 0;
// Their weapon's last shot time, and their tick as a simulation time: what the frame places and judges them by.
static float pendingShotTime = -1.f;
static float pendingShotSimulationTime = -1.f;
static float frameShotTime = -1.f;
static float frameShotSimulationTime = -1.f;
// G15 probe: network updates, and how many ticks the newest simulation time moved at each.
static int networkUpdates = 0;
static int stateTickSteps[4] = {};  // 0, 1, 2, 3 or more ticks
static int lastStateTick = -1;
// Shots that arrived on a frame repeating its tick, held for the next tick (PublishPanel), and that tick; and their
// last shot time and tick (simulation time's), for joining them to the game's record of them (JudgeShot).
static int heldShots = 0;
static int heldShotsTick = -1;
static float heldShotTime = -1.f;
static float heldShotSimulationTime = -1.f;

// First shots per round and per player (measurement spec G12, hud_tally.h): the spectated player's shots come from the
// shot row, with the panel's own verdict; everyone else's are read at each network update (CountOtherPlayersShots).
static HudFirstShotTally firstShotTally;
// The tick on screen less the demo's, held steady (hud_tally.h): the tally files each shot by its own tick through it.
static HudSteadyLead steadyLead;

// The tally's tick for a shot on simulation tick shotTick (-1 unknown): on the demo's counter by the steady lead, else
// fallback (the frame's demo tick, less how far the shot was before the tick it shows).
static int TallyTick(int shotTick, int fallback) {
    return shotTick >= 0 && steadyLead.Has() ? shotTick - steadyLead.Value() : fallback;
}
// The other players' magazines, and their active weapon's mode and scope at the previous network update: a shot is
// judged by the limit it was fired with (HudShotLimit). state: their reading at that update (G15).
struct OtherPlayer {
    HudShotDetector detector;
    uint32_t weapon = 0;
    int weaponMode = -1;
    int isScoped = -1;
    HudStateHistory states;
    // Spectated at the last network update: the shot row has its shots (CountOtherPlayersShots).
    bool isSpectated = false;
};
// The burst rule for the first-shot tally, by player slot: their gun's recovery from each shot (hud_recovery.h). Apart
// from OtherPlayer, which starts over when the pawn goes: a shot on the tick the player died is only known from its
// record a few ticks later (RecordOnlyShots), and belongs to that life's bursts. The clock starts over when the player
// is alive again (otherClockDead), or after a seek.
static std::vector<HudRecoveryClock> otherClocks(maxPlayerSlots);
static std::vector<bool> otherClockDead(maxPlayerSlots, false);

// A shot is placed on its tick up to this far behind the tick on screen; one further back was before a seek.
constexpr int kMaxShotTicksBehind = 64;

// The spectated player's shots on ticks the game never read, or after skipped ticks (measurement spec G15), from the
// network updates since the last frame: ticksBefore is how far before the update's newest tick the shot was.
struct UnreadShot {
    int ticksBefore;
    int tick;  // the demo tick, once the frame that takes it is known
    HudShotVerdict verdict;
    int shots;
    float speed;
    float threshold;
    bool isTickRead;
    float lastShotTime;
    float simulationTime;
    // A shot only its record has (RecordOnlyShots): judged already, by its own gun, from these facts.
    bool hasGame = false;
    HudShotGame game;
    HudFactsSource factsSource = HudFactsSource::Live;
    uint16_t itemDef = 0;
    int weaponMode = 0;
};
static std::vector<UnreadShot> pendingUnreadShots;
// The spectated player's record-only shots, from the network update that found them to the frame that shows a tick
// after them (UpdateHud).
static std::vector<UnreadShot> pendingRecordOnly;
static std::vector<UnreadShot> frameUnreadShots;
static std::vector<UnreadShot> heldUnreadShots;
// The spectated player's readings at the last network updates, and whether ticks were skipped since the last frame.
static HudStateHistory spectatedStates;
static int spectatedStatePawnIndex = 0;
// The spectated player's shots, from the network update that showed them to the frame that shows their tick
// (CountShots, TakeQueuedShots). tick: the first tick whose state shows the shot, in the simulation time's numbering.
// first and last: the ticks it can be on, when one update brought several shots (HudShotSpan); tick is one of them.
struct QueuedShot {
    int shots;
    float lastShotTime;
    int tick;
    int first;
    int last;
};
static std::vector<QueuedShot> queuedShots;
// The spectated player's reading at the last network update: its simulation tick, pawn and weapon (CountShots). A
// shot counted at an update wasn't in it, which settles a shot time on a tick (HudShotTickFromTime).
static int previousReadingTick = -1;
static int previousReadingPawnIndex = 0;
static uint32_t previousReadingWeapon = 0;
static bool pendingSpectatedGap = false;
static bool frameSpectatedGap = false;
// The tick on screen at the last frame, to see ticks skipped (UpdateHud).
static int lastGapShownTick = -1;

static std::vector<OtherPlayer> otherPlayers(maxPlayerSlots);

// The game's own record of every shot (hud_fire_bullets.h), from the network messages, and every player's last ticks
// as the network updates left them (hud_game_shot.h): what a shot is judged by (Rule V, F and P). By player slot.
// The store on the heap: a large static the compiler put in read-only data crashed the game (finding 12).
static HudFireBulletsStore& fireBullets = *new HudFireBulletsStore();
static std::vector<HudGameTicks> gameTicks(maxPlayerSlots);
// For the log: records read, ones that didn't decode, and the shots joined to one, the shot row's and the tally's.
static int fireBulletsRead = 0;
static int fireBulletsUnreadable = 0;
static bool hasLoggedFireBullets = false;
static int rowShotsJudged = 0;
static int rowShotsJoined = 0;
static int rowShotsByRecord = 0;
static int tallyShotsJudged = 0;
static int tallyShotsJoined = 0;
static int tallyShotsByRecord = 0;
static int recoveringShots = 0;
static int recordOnlyShots = 0;
static int recordOnlyDying = 0;
static int loggedRecordOnly = 0;

void HudOnFireBulletsMessage(const void* engineMessage) {
    std::string bytes;
    if (!HudEngineMessageBytes(engineMessage, &bytes)) {
        return;
    }
    HudFireBullets record;
    if (!HudDecodeFireBullets((const uint8_t*)bytes.data(), bytes.size(), &record)) {
        if (fireBulletsUnreadable++ == 0) {
            Log("HUD: a FireBullets record didn't decode (%zu bytes)", bytes.size());
        }
        return;
    }
    fireBulletsRead++;
    fireBullets.Add(record);
    if (!hasLoggedFireBullets) {
        hasLoggedFireBullets = true;
        Log("HUD: first FireBullets record: tick %d, pawn %d, item %u, mode %u, inaccuracy %.7f, spread %.7f, recoil "
            "index %.3f, %s",
            record.tick, HudFireBulletsEntityIndex(record.player), record.itemDef, record.mode,
            record.values.inaccuracy, record.values.spread, record.values.recoilIndex,
            record.values.hasExtra ? "with Extra" : "no Extra");
    }
}

static HudHistoryFile historyFile;
static HudAlignment historyAlignment;
// Which facts judged the shots (HudFactsSource), for the log.
static int factsFromFile = 0;
static int factsFromExtra = 0;
static int factsLive = 0;

// The history file's part of a live shot (HudLiveShot): the file and the player's row, when it's lined up with the
// shown ticks and has a shot table (version 5). The file's ticks are the shown ticks plus the alignment's offset.
static void WithHistoryFile(uint64_t steamId, int controllerIndex, HudLiveShot* shot) {
    if (!historyFile.IsOpen() || !historyAlignment.isLinedUp || !historyFile.HasShotTable()) {
        return;
    }
    shot->fileRow = historyFile.FindPlayer(steamId, controllerIndex);
    shot->file = shot->fileRow >= 0 ? &historyFile : nullptr;
    shot->fileOffset = historyAlignment.shownOffset;
}

static void CountFacts(HudFactsSource source) {
    factsFromFile += source == HudFactsSource::File ? 1 : 0;
    factsFromExtra += source == HudFactsSource::Extra ? 1 : 0;
    factsLive += source == HudFactsSource::Live ? 1 : 0;
}

// A shot's Rule V and P answer (hud_game_shot.h): its record, found by pawn, gun and tick, and the best facts there are
// (HudJudgeLiveShot): the history file's entry, else the shooter's ticks kept (gameTicks), with Extra's attack time.
// shotTick: the shot's tick in the simulation time's numbering; lastShotTime: the weapon's m_fLastShotTime, -1
// unknown. The record's tick is the shot time's whole tick; without the time, the tick before.
static HudShotGame JudgeShot(int slot, int pawnIndex, uint16_t gun, int shotTick, float lastShotTime, uint64_t steamId,
                             int controllerIndex, HudFactsSource* source) {
    HudLiveShot shot;
    shot.weapon = gun != 0 ? FindHudWeapon(gun) : nullptr;
    shot.shotTick = shotTick;
    shot.ticks = slot >= 0 && slot < maxPlayerSlots ? &gameTicks[(size_t)slot] : nullptr;
    int expected = lastShotTime >= 0.f ? HudFireBulletsTickOf(lastShotTime, tickInterval) : shotTick - 1;
    shot.record = shotTick >= 0 && pawnIndex > 0 ? fireBullets.Find(pawnIndex, gun, expected, 1) : nullptr;
    WithHistoryFile(steamId, controllerIndex, &shot);
    HudLiveJudgement judgement = HudJudgeLiveShot(shot, tickInterval);
    *source = judgement.source;
    CountFacts(judgement.source);
    return judgement.game;
}

// The spectated player's limit on the last tick drawn, for the next tick's shots (PublishPanel).
static HudShotLimit lastTickLimit;
static int lastTickLimitTick = -1;
// And its gun, for the next tick's shots' burst rule; itemDef 0: none kept (a restore), the tick's own is taken.
static HudRecoveryInput lastTickRecovery;
static HudRound gameRound;
// The demo fills the networked velocity: the other players' shots are judged on it, and stay unknown until the
// spectated player's speed has shown it filled (older demos declare it and leave it empty, hud_velocity.h).
static bool isNetworkedVelocityTrusted = false;

// The other players' shots from the network updates since the last frame, for the next frame's tick (see
// RecordOtherPlayersShots), and the tick of the frame that last took them.
struct PendingOtherShot {
    uint64_t player;
    HudShotRow row;
    HudShotVerdict verdict;
    int ticksBefore = 0;  // the shot's tick before the update's newest (G15)
    int shotTick = -1;    // from the last shot time, in the simulation time's numbering; -1 unknown
    HudBurstStart start = HudBurstStart::Unknown;  // the burst rule's (otherClocks)
    int windowTicks = kHudFallbackBurstGapTicks;   // HudRecoveryWindowTicks of the gun
};
static std::vector<PendingOtherShot> pendingOtherShots;
static int otherShotsFrameTick = -1;

// Another player's shot as the burst rule judged it (HudJudgeBurstShot), into its row and the log's counts.
static void NoteTallyShot(PendingOtherShot& pending, const HudJudgedShot& judged, const HudShotGame& game) {
    pending.verdict = judged.verdict;
    pending.row.verdict = HudShotVerdictName(judged.verdict);
    pending.row.verdictSource = HudVerdictSourceName(game.isJudged);
    pending.row.cause = HudFreshCauseName(judged.freshCause);
    tallyShotsJudged++;
    tallyShotsJoined += game.hasRecord ? 1 : 0;
    tallyShotsByRecord += game.isJudged ? 1 : 0;
    recoveringShots += judged.verdict == HudShotVerdict::Recovering ? 1 : 0;
}

// The graph after a seek or a switch of player (hud_history_store.h): what the panel took live, kept across seeks,
// and the history file the launcher has written for this demo, once it lines up with what the game shows.
// Made with the first tick kept: CS2 without a demo doesn't hold its slots.
static HudRetention* retention = NULL;
// Goes up whenever the graph starts over (a seek, another player), so a tick watched again replaces its record.
static uint32_t retentionPass = 1;
static bool isGraphRestorePending = true;
static bool wasGraphRestoredThisFrame = false;
static int historyFilePollFrames = 0;
static bool hasReadHistoryFilePath = false;
static std::wstring historyFilePath;
static std::string historyFileError;
// How the file lines up with the shown ticks, worked out from the live ticks kept (HudAlignHistoryFile), and the tick
// it was last tried on.
static int historyAlignmentTick = -1;
static bool hasLoggedAlignmentFailure = false;
// The graph starts over: rebuild it from what's known about the ticks before (RestoreGraph) on the next frame watched.
static void RequestGraphRestore() {
    retentionPass++;
    isGraphRestorePending = true;
}

static bool hasLoggedUnreadablePlayers = false;

static void ApplyWeapon(const HudPawnReading& reading) {
    snapshot.weaponDefinitionIndex = reading.weaponDefinitionIndex;
    snapshot.weaponItemDef = reading.weapon != NULL ? reading.weapon->itemDefinitionIndex : 0;
    snapshot.weaponMode = reading.weaponMode;
    snapshot.hasAccuracyPenalty = reading.hasAccuracyPenalty;
    snapshot.accuracyPenalty = reading.accuracyPenalty;
    snapshot.isWeaponKnown = reading.weapon != NULL;
    snapshot.weaponClassName = reading.weapon != NULL ? reading.weapon->className : reading.designerName;
    snapshot.weaponCategory = reading.weapon != NULL ? reading.weapon->category : HudWeaponCategory::Other;
    snapshot.hasScopedSpeed =
        reading.weapon != NULL && reading.weapon->maxSpeedScoped != reading.weapon->maxSpeedUnscoped;
    HudWeaponLimit limit = HudLimitOf(reading);
    snapshot.modeIndex = limit.modeIndex;
    snapshot.maxSpeed = limit.maxSpeed;
    snapshot.threshold = limit.threshold;
    snapshot.showsThreshold = limit.showsThreshold;
}

static bool UpdateSpectated(uint8_t* entitySystem, int tick) {
    SpectatedPlayer spectated;
    if (!GetSpectatedPlayer(&spectated)) {
        return false;
    }

    CEntityIdentity* controller = FindPlayerController(spectated.controllerEntityIndex, spectated.steamId);
    HudPawnReading reading;
    if (controller == NULL || !HudReadPawn(entitySystem, controller, &reading)) {
        return false;
    }

    snapshot.steamId = spectated.steamId;
    snapshot.controllerIndex = spectated.controllerEntityIndex;
    snapshot.pawnIndex = reading.pawnIndex;
    snapshot.isAlive = reading.isAlive;
    memcpy(snapshot.position, reading.position, sizeof(snapshot.position));
    snapshot.isNetworkPosition = reading.isNetworkPosition;
    snapshot.hasSimulationTime = reading.hasSimulationTime;
    snapshot.simulationTime = reading.simulationTime;
    snapshot.interpolationFrame = reading.interpolationFrame;
    snapshot.hasServerVelocity = reading.hasServerVelocity;
    memcpy(snapshot.serverVelocity, reading.serverVelocity, sizeof(snapshot.serverVelocity));
    snapshot.hasClientVelocity = reading.hasClientVelocity;
    memcpy(snapshot.clientVelocity, reading.clientVelocity, sizeof(snapshot.clientVelocity));
    snapshot.hasAbsVelocity = reading.hasAbsVelocity;
    memcpy(snapshot.absVelocity, reading.absVelocity, sizeof(snapshot.absVelocity));
    snapshot.isScoped = reading.isScoped;
    snapshot.hasVelocityModifier = reading.hasVelocityModifier;
    snapshot.velocityModifier = reading.velocityModifier;
    snapshot.velocityModifierTick = reading.velocityModifierTick;
    snapshot.isOnGround = reading.isOnGround;
    snapshot.isCrouched = reading.isCrouched;

    HudVelocityInput input;
    input.tick = tick;
    input.pawnIndex = reading.pawnIndex;
    input.isAlive = reading.isAlive;
    input.x = reading.position[0];
    input.y = reading.position[1];
    input.z = reading.position[2];
    input.hasInterpolationFrame = reading.interpolationFrame != -1;
    input.interpolationFrame = (uint8_t)(reading.interpolationFrame & 0xff);
    input.hasNetworkedVelocity = reading.hasServerVelocity && !HudIsDeltaForced();
    input.networkedX = reading.serverVelocity[0];
    input.networkedY = reading.serverVelocity[1];
    input.networkedZ = reading.serverVelocity[2];
    snapshot.velocity = velocityTracker.Update(input);
    HudLogRawVelocityOnce(reading.pawn, snapshot.velocity.deltaSpeed);

    ApplyWeapon(reading);

    // The keys of the tick on screen, not the latest decoded ones, which run ahead of it (hud_keys.h).
    int playerSlot = spectated.controllerEntityIndex - 1;
    if (!HudReadShownTick(entitySystem, reading.pawnIndex, reading, tickInterval, &shownTick,
                          &snapshot.isKeysTickOwn)) {
        shownTick = -1;
    }
    snapshot.keysTick = shownTick;
    snapshot.networkTick = lastNetworkOtherTick;
    // The ground state read at the newest network update runs ahead of the screen while TrueView does: jumps and
    // landings came 2 ticks early (50 ticks in 100 s on FURIA vs NaVi, 4 Nov 2026). The networked velocity doesn't, and
    // in the demos it is never vertical on the ground (2.2 million ticks) and vertical in the air but on the first
    // tick of a jump or a fall. So meanwhile, a vertical speed is in the air and none is on the ground: that first
    // tick reads on the ground, 2 in 100 s. Otherwise the ground state read is exact, also on the landing tick, where
    // the velocity still shows the fall.
    bool isStateAhead = HudIsStateAhead();
    if (isStateAhead && snapshot.isOnGround != -1 && reading.hasServerVelocity && isNetworkedVelocityTrusted) {
        snapshot.isOnGround = reading.serverVelocity[2] == 0.f ? 1 : 0;
    }
    snapshot.hasButtons = HudKeysShown(playerSlot, shownTick, &snapshot.buttons);
    if (!snapshot.hasButtons) {
        snapshot.buttons = 0;
    }

    return true;
}

// Tests T1 and T4 need every player, not only the one the camera follows: one row per alive player per tick.
static void ProbeAllPlayers(uint8_t* entitySystem, int tick) {
    if (!HudCsvIsProbing(tick)) {
        return;
    }

    PlayerController controllers[maxPlayerSlots];
    int count = ListPlayerControllers(controllers, maxPlayerSlots);
    for (int i = 0; i < count; i++) {
        const PlayerController& controller = controllers[i];
        if (controller.isHltv || !controller.isAlive) {
            continue;
        }

        CEntityIdentity* identity = FindPlayerController(controller.entityIndex, controller.steamId);
        HudPawnReading reading;
        if (identity == NULL || !HudReadPawn(entitySystem, identity, &reading) || !reading.isAlive) {
            continue;
        }

        HudProbeRow row;
        row.tick = tick;
        row.steamId = controller.steamId;
        row.pawnIndex = reading.pawnIndex;
        memcpy(row.position, reading.position, sizeof(row.position));
        row.hasServerVelocity = reading.hasServerVelocity;
        memcpy(row.serverVelocity, reading.serverVelocity, sizeof(row.serverVelocity));
        row.interpolationFrame = reading.interpolationFrame;
        row.weaponClassName = reading.weapon != NULL ? reading.weapon->className : reading.designerName;
        row.weaponMode = reading.weaponMode;
        row.isScoped = reading.isScoped;
        row.hasSimulationTime = reading.hasSimulationTime;
        row.simulationTime = reading.simulationTime;
        int playerSlot = controller.entityIndex - 1;
        row.hasButtons = HudKeysShown(playerSlot, shownTick, &row.buttons);
        HudCsvWriteProbeRow(row);
    }
}

// The developer console may be off, so the panel is on unless the settings file says csdm_buttons_overlay false. Set
// through the convar so its value matches and the console command still toggles it.
static void ShowPanelUnlessHidden() {
    if (hasCheckedDefaultVisibility) {
        return;
    }
    hasCheckedDefaultVisibility = true;
    if (HudIsPanelHiddenInSettings() || IsButtonsOverlayVisible()) {
        return;
    }

    CachedConVar convar = {"csdm_buttons_overlay"};
    if (!WriteConVarBool(convar, true)) {
        SetButtonsOverlayVisible(true);
    }
    Log("HUD: panel shown by default");
}

// CS2's play button resumes at 1x (hud_playback.h): set the slow motion the demo was paused in back, on the frame it
// resumes, so at most this frame plays at 1x. True when it did.
static bool KeepSlowMotionOnResume(ISource2EngineToClient* engine) {
    float keep = resumeSpeed.Update(snapshot.isPaused, snapshot.timeScale, snapshot.isSkipping);
    if (keep <= 0.f) {
        return false;
    }

    char command[48];
    snprintf(command, sizeof(command), "demo_timescale %g", keep);
    engine->ExecuteClientCmd(0, command, true);
    Log("HUD: resumed at 1x from a pause in slow motion, speed set back to %gx", keep);
    return true;
}

// Pauses and resumes in the log, with the tick each read, and the step back once while paused and once after the
// resume (hud_playback.h).
static void LogPauseChanges(int readTick, int tick) {
    if (snapshot.isPaused != wasPausedLastFrame) {
        wasPausedLastFrame = snapshot.isPaused;
        hasLoggedPauseStepBack = false;
        Log("HUD: %s at tick %d, %gx", snapshot.isPaused ? "paused" : "resumed", readTick, snapshot.timeScale);
    }
    if (tick != readTick && !hasLoggedPauseStepBack) {
        hasLoggedPauseStepBack = true;
        Log("HUD: %s frame read tick %d, kept tick %d (not a seek)", snapshot.isPaused ? "paused" : "resumed", readTick,
            tick);
    }
}

// This frame's tick jumped (HandleSeek), for the camera follow (hud_review.h).
static bool wasSeekThisFrame = false;

// Playback jumped, or the demo stopped: the graph starts over, and no shot or reading in flight belongs to what plays
// next.
static void ForgetShotsInFlight() {
    panelFrame.history.Clear();
    RequestGraphRestore();
    // The magazine jumps with the rest of the state: the detector starts over on the tick jump, and anything counted
    // during the seek isn't a shot.
    shotTracker.Clear();
    pendingShots = 0;
    pendingOtherShots.clear();
    pendingUnreadShots.clear();
    heldUnreadShots.clear();
    spectatedStates.Clear();
    queuedShots.clear();
    HudClearStateAhead();
    for (OtherPlayer& other : otherPlayers) {
        other.states.Clear();
    }
    for (HudRecoveryClock& clock : otherClocks) {
        clock.Clear();
    }
    pendingRecordOnly.clear();
    // The records of the stretch played before it aren't record-only shots of the one after.
    fireBullets.SetWatchedFrom(INT_MAX);
    firstShotTally.Break();
    steadyLead.Clear();
    lastGapShownTick = -1;
}

// A seek clears the speed graph. The keys need nothing here: hud_keys.cpp notices the break in the command numbers.
// Clearing the decoder's baselines here lost the keys for minutes after some seeks (M4): the game reports several tick
// jumps during one seek, some after it has already decoded the full commands of the snapshot it jumped to.
static void HandleSeek(int tick) {
    bool isSeek = lastFrameTick >= 0 && (tick < lastFrameTick || tick - lastFrameTick > kHudMaxTickJump);
    lastFrameTick = tick;
    wasSeekThisFrame = isSeek;
    if (!isSeek) {
        return;
    }
    ForgetShotsInFlight();
    Log("HUD: seek to tick %d", tick);
}

// The live record of a tick of the spectated player, in this pass (hud_history_store.h). None while fast-forwarding
// through a seek: those frames skip ticks and drop their shots (UpdateHud), and kept, they'd replace the watched
// records of the ticks they pass.
static HudTickRecord* LiveRecord(int recordTick) {
    if (recordTick < 0 || snapshot.isSkipping) {
        return NULL;
    }
    if (retention == NULL) {
        retention = new HudRetention();
    }
    return &retention->Live(recordTick, HudPlayerKey(snapshot.steamId, snapshot.controllerIndex), snapshot.pawnIndex,
                            retentionPass);
}

static HudTickRecord* RetainSample(int sampleTick) {
    const HudHistorySample* sample = panelFrame.history.At(sampleTick);
    HudTickRecord* record = sample != NULL ? LiveRecord(sampleTick) : NULL;
    if (record != NULL) {
        record->hasSample = true;
        record->sample = *sample;
    }
    return record;
}

static void ApplyCall(int recordTick, const HudTrackerCall& call) {
    shotTracker.Apply(call);
    HudTickRecord* record = LiveRecord(recordTick);
    if (record != NULL) {
        HudRecordCall(record, call);
    }
}

// The history file's tick for this frame's demo tick, as an offset: the file lines up with the shown ticks, and the
// shown tick runs a steady number of ticks ahead of the demo's at this playback speed (HudShownLead), else this
// frame's. False until the file has lined up (UpdateHistoryFile).
static bool HistoryFileOffset(int tick, int* offset, int* lead) {
    if (!historyFile.IsOpen() || !historyAlignment.isLinedUp || retention == NULL) {
        return false;
    }
    if (!HudShownLead(*retention, snapshot.timeScale, lead)) {
        if (shownTick < 0) {
            return false;
        }
        *lead = shownTick - tick;
    }
    *offset = *lead + historyAlignment.shownOffset;
    return true;
}
// Rebuilds the graph and the shot row from the ticks before this one (HudRestoreGraph), then sets the panel up as if
// the tick before had just been drawn: the slow-motion blend starts from its speed, and this tick's shots are judged
// by its limit.
static void RestoreGraph(int tick) {
    auto start = std::chrono::steady_clock::now();
    HudRestoreRequest request;
    request.tick = tick;
    request.player = HudPlayerKey(snapshot.steamId, snapshot.controllerIndex);
    request.pawnIndex = snapshot.pawnIndex;
    request.retention = retention;
    int offset = 0;
    int lead = 0;
    if (HistoryFileOffset(tick, &offset, &lead)) {
        request.file = &historyFile;
        request.fileOffset = offset;
    }
    HudRestoreResult result = HudRestoreGraph(request, &panelFrame.history, &shotTracker);
    wasGraphRestoredThisFrame = true;
    // What was rebuilt, before this frame's own tick goes in: right after a seek the game can show the tick before's
    // state for a frame, and at 4x one update brings several ticks' shots. Its newest tick is tick - 1.
    if (HudCsvIsEnabled()) {
        HudCsvWriteGraphDump("restore", tick - 1, snapshot.steamId, panelFrame.history, shotTracker);
    }
    if (result.hasLast && result.last.sample.isDrawn) {
        panelTick = tick - 1;
        panelFrame.speed = result.last.sample.speed;
        lastTickLimit = result.last.limit;
        lastTickLimitTick = tick - 1;
        lastTickRecovery = HudRecoveryInput();
    }
    double microseconds = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
    if (result.liveTicks + result.fileTicks > 0) {
        Log("HUD: graph restored at tick %d (%gx): %d ticks kept from watching, %d from the history file (file tick = "
            "demo tick %+d, shown %+d ahead), from tick %d, %d shot markers, %.0f us",
            tick, snapshot.timeScale, result.liveTicks, result.fileTicks, offset, lead, result.firstTick, result.shots,
            microseconds);
    } else {
        Log("HUD: graph starts at tick %d: nothing known before it%s", tick,
            historyFile.IsOpen() && request.file == NULL ? " (history file not lined up yet)" : "");
    }
}

// Opens the history file the launcher names in HUD_HISTORY_FILE once it's there (it's written while the game starts),
// then lines it up with the live ticks at the current playback speed, once a second until it does.
static void UpdateHistoryFile(int tick) {
    if (!hasReadHistoryFilePath) {
        hasReadHistoryFilePath = true;
        historyFilePath = GetEnv(Widen(kHudEnvHistoryFile).c_str());
        if (!historyFilePath.empty()) {
            Log("HUD: history file expected at %s", Narrow(historyFilePath).c_str());
        }
    }
    if (historyFilePath.empty()) {
        return;
    }
    if (!historyFile.IsOpen()) {
        if (++historyFilePollFrames < 64) {
            return;
        }
        historyFilePollFrames = 0;
        std::string error;
        if (!historyFile.Open(historyFilePath.c_str(), &error)) {
            if (error != historyFileError && error != HudHistoryFile::kNotOpened) {
                Log("HUD: history file not used: %s", error.c_str());
            }
            historyFileError = error;
            return;
        }
        const char* shotsFrom = historyFile.HasShotTable()                                    ? "FireBullets"
                                : (historyFile.Flags() & kHudHistoryShotsFromGameEvents) != 0 ? "game event"
                                                                                              : "last shot time";
        Log("HUD: history file loaded: %s, %d players, ticks %d to %d, %s shots", historyFile.MapName().c_str(),
            historyFile.PlayerCount(), historyFile.FirstTick(), historyFile.LastTick(), shotsFrom);
        historyAlignmentTick = -1;
    }

    // Once a second until it lines up; then that holds at any playback speed.
    if (historyAlignment.isLinedUp || snapshot.isSkipping || snapshot.isPaused || retention == NULL ||
        (historyAlignmentTick != -1 && tick >= historyAlignmentTick && tick - historyAlignmentTick < 64)) {
        return;
    }
    historyAlignmentTick = tick;
    historyAlignment = HudAlignHistoryFile(*retention, historyFile);
    if (historyAlignment.isLinedUp) {
        Log("HUD: history file lines up at shown tick %+d: %d of %d moving ticks match within %g u/s, %d bit for bit; "
            "next best offset %d",
            historyAlignment.shownOffset, historyAlignment.matched, historyAlignment.compared, kHudAlignTolerance,
            historyAlignment.exact, historyAlignment.secondBest);
        // What's on screen started before the file could be used: fill in what came before it.
        isGraphRestorePending = true;
    } else if (historyAlignment.compared >= 4 * kHudAlignMinTicks && !hasLoggedAlignmentFailure) {
        hasLoggedAlignmentFailure = true;
        Log("HUD: history file doesn't line up with this demo: at best shown tick %+d, %d of %d moving ticks match",
            historyAlignment.shownOffset, historyAlignment.matched, historyAlignment.compared);
    }
}
static bool FileOffset(int tick, int* offset) {
    int lead = 0;
    return HistoryFileOffset(tick, offset, &lead);
}

static HudReviewFrame ReviewFrame() { return {snapshot, wasSeekThisFrame, historyFilePath, historyFile, FileOffset}; }

// The panel on the player's clock (hud_player_clock.h). Once TrueView has run a player ahead, the panel follows the
// history file at their tick, where the picture is, rather than the readings of the tick on screen. It stays live
// until the file lines up, while fast-forwarding, and where the file doesn't have the player alive.
static HudPlayerClock playerClock;
static HudFileFollower& fileFollower = *new HudFileFollower();
static HudPanelFrame& followFrame = *new HudPanelFrame();
static uint64_t followPlayer = 0;
static int followPawnIndex = 0;
static bool wasFollowing = false;
// Slow motion glides between the panel's ticks, which on the player's clock change on other frames than the demo's.
static HudTickClock followClock;
static double frameNowSeconds = 0.0;

static void NotePlayerClock() {
    int simulationTick =
        snapshot.isValid && snapshot.hasSimulationTime ? HudSimulationTick(snapshot.simulationTime, tickInterval) : -1;
    playerClock.Update(HudPlayerKey(snapshot.steamId, snapshot.controllerIndex), snapshot.pawnIndex,
                       snapshot.isValid && snapshot.isAlive, snapshot.isSkipping, snapshot.isValid ? shownTick : -1,
                       simulationTick);
    snapshot.playerTick = playerClock.Tick();
}

// The tick on screen read from the spectated player's own time (nobody else counted, finding 50) is TrueView's once it
// runs them ahead: 3 to 5 ticks past the snapshot on 4% of the frames on a FACEIT demo, which raised the lead the
// history file lines up by. Those frames don't count for it.
static bool IsShownTickTheSnapshots() { return !(snapshot.isKeysTickOwn && playerClock.HasRunAhead()); }

// The frame to publish: the live one, or a copy with the history file's state of the player's tick.
static const HudPanelFrame& PlayerClockFrame(int tick) {
    snapshot.panelTick = -1;
    uint64_t player = HudPlayerKey(snapshot.steamId, snapshot.controllerIndex);
    int offset = 0;
    int lead = 0;
    bool canFollow = snapshot.isValid && snapshot.isAlive && !snapshot.isSkipping && playerClock.HasRunAhead() &&
                     playerClock.Tick() >= 0 && HistoryFileOffset(tick, &offset, &lead);
    if (player != followPlayer || snapshot.pawnIndex != followPawnIndex) {
        fileFollower.Clear();
        followPlayer = player;
        followPawnIndex = snapshot.pawnIndex;
    }
    // In the graph's numbering, the demo tick's: the shown tick less its lead (HistoryFileOffset).
    bool isFollowing = canFollow && fileFollower.Follow(historyFile, offset, player, playerClock.Tick() - lead);
    if (isFollowing != wasFollowing) {
        wasFollowing = isFollowing;
        Log("HUD: panel %s at tick %d (player's tick %d, %d past the tick shown)",
            isFollowing ? "follows the history file on the player's clock" : "back on the tick shown", tick,
            playerClock.Tick(), playerClock.Lead());
    }
    if (!isFollowing) {
        fileFollower.Clear();
        return panelFrame;
    }

    const HudFileRecord& state = fileFollower.State();
    const HudTickRecord& record = fileFollower.Record();
    followFrame = panelFrame;
    followFrame.history = fileFollower.History();
    followFrame.shots = fileFollower.Tracker();
    followFrame.speed = record.sample.speed;
    const HudHistorySample* before = followFrame.history.At(fileFollower.Tick() - 1);
    followFrame.previousSpeed = before != nullptr ? before->speed : record.sample.speed;
    const HudWeaponSpeed* weapon = state.itemDef != 0 ? FindHudWeapon(state.itemDef) : nullptr;
    HudWeaponLimit limit = HudWeaponLimitOf(weapon, state.weaponMode, state.isScoped);
    followFrame.showsThreshold = limit.showsThreshold;
    followFrame.maxSpeed = limit.maxSpeed;
    followFrame.threshold = limit.threshold;
    followFrame.isScoped = state.isScoped == 1;
    if (weapon != nullptr) {
        snprintf(followFrame.weaponName, sizeof(followFrame.weaponName), "%s", HudWeaponDisplayName(weapon->className));
    }
    followFrame.tickFraction =
        followClock.Update(fileFollower.Tick(), snapshot.isPaused, snapshot.isSkipping ? 1.f : snapshot.timeScale,
                           frameNowSeconds, tickInterval);
    followFrame.hasInputData = state.hasButtons;
    followFrame.buttons = state.hasButtons ? state.buttons : 0;
    followFrame.isOnGround = followFrame.isLimitUnknown ? -1 : record.sample.isOnGround;
    // The hit's slowdown on that tick: the file's (version 8). The live readings come with the tick on screen, up to 7
    // ticks behind, and after a hit the modifier can hold still for a few ticks; older files take their line carried
    // on (hud_hits.h).
    followFrame.velocityModifier =
        state.modifier >= 0.f ? (state.modifier < 1.f ? state.modifier : 1.f)
                              : hitDetector.ModifierAt(fileFollower.Tick(), fileFollower.Tick() + lead, tickInterval);

    snapshot.panelTick = fileFollower.Tick();
    snapshot.panelSpeed = followFrame.speed;
    snapshot.panelPreviousSpeed = followFrame.previousSpeed;
    snapshot.panelFraction = followFrame.tickFraction;
    snapshot.panelModifier = followFrame.velocityModifier;
    snapshot.panelButtons = followFrame.buttons;
    snapshot.panelOnGround = followFrame.isOnGround;
    const HudShotSummary& burst = followFrame.shots.Summary();
    snapshot.panelBurstTick = burst.hasShot ? burst.tick : -1;
    snapshot.panelBurstVerdict = burst.verdict;
    return followFrame;
}

static int lastGraphDumpTick = -1;

// The graph as published this frame, to hud-graph.csv: on a frame it was rebuilt on (RestoreGraph wrote the rebuilt
// part before), and on the ticks HUD_DEV_GRAPH_DUMPS asks for (the first frame of each).
static void DumpGraph(int tick) {
    if (!HudCsvIsEnabled()) {
        return;
    }
    bool isAsked = tick != lastGraphDumpTick && HudIsGraphDumpTick(tick);
    if (!wasGraphRestoredThisFrame && !isAsked) {
        return;
    }
    lastGraphDumpTick = tick;
    HudCsvWriteGraphDump(wasGraphRestoredThisFrame ? "after-restore" : "tick", tick, snapshot.steamId,
                         panelFrame.history, panelFrame.shots);
}

// The logs' copy of what the panel shows (HudSnapshot's last block), from the frame about to be published and with the
// same functions the panel draws it with.
static void NoteShownForLogs() {
    const HudShotSummary& shot = shotTracker.Summary();
    snapshot.burstTick = shot.hasShot ? shot.tick : -1;
    snapshot.burstVerdict = shot.verdict;
    snapshot.timingTicks = HudTimingTicks(shot);
    snapshot.isBurstStopFromHit = shot.hasShot && shot.isStopFromHit;
    HudFormatShotTiming(shot, panelFrame.tickInterval, snapshot.timingText, sizeof(snapshot.timingText));
    snapshot.previousSpeed = panelFrame.previousSpeed;
    snapshot.tickFraction = panelFrame.tickFraction;
    snapshot.drawnSpeed = HudDrawnSpeed(panelFrame.previousSpeed, panelFrame.speed, panelFrame.tickFraction);
    snapshot.liveState = HudLiveStateFor(panelFrame.hasPlayer, panelFrame.showsThreshold, panelFrame.isOnGround,
                                         snapshot.drawnSpeed, panelFrame.threshold);
    HudFormatLimitDistance(snapshot.liveState, snapshot.drawnSpeed, panelFrame.threshold, panelFrame.isLimitUnknown,
                           snapshot.distanceText, sizeof(snapshot.distanceText));
}

// A shot the shot row took, as it judged it: counted for the log, filed in the first-shot tally and written to
// hud-shots.csv. row: what only the caller knows.
static void NoteRowShot(uint64_t player, const HudJudgedShot& judged, bool hasRecord, int tallyTick, int windowTicks,
                        HudFactsSource facts, HudShotRow row) {
    rowShotsJudged++;
    rowShotsJoined += hasRecord ? 1 : 0;
    rowShotsByRecord += judged.isFromRecord ? 1 : 0;
    recoveringShots += judged.verdict == HudShotVerdict::Recovering ? 1 : 0;
    HudTallyRecord record = firstShotTally.Record(player, tallyTick, gameRound.number, judged.verdict, true,
                                                  shotTracker.LastShotStart(), windowTicks);
    row.tick = tallyTick;
    row.steamId = snapshot.steamId;
    row.round = gameRound.number;
    row.verdict = HudShotVerdictName(judged.verdict);
    row.verdictSource = HudVerdictSourceName(judged.isFromRecord);
    row.cause = HudFreshCauseName(judged.freshCause);
    row.facts = HudFactsSourceName(facts);
    row.record = HudTallyRecordName(record);
    HudCsvWriteShotRow(row);
}

static void PublishPanel(int tick) {
    panelFrame.hasPlayer = snapshot.isValid;
    panelFrame.arePlayersUnreadable = !snapshot.isValid && hasLoggedUnreadablePlayers;
    wasGraphRestoredThisFrame = false;
    if (!snapshot.isValid) {
        panelFrame.history.Clear();
        shotTracker.Clear();
        panelFrame.shots.Clear();
        heldShots = 0;
        historySteamId = 0;
        if (!isGraphRestorePending) {
            RequestGraphRestore();
        }
        HudPublishPanelFrame(panelFrame);
        return;
    }

    if (snapshot.steamId != historySteamId || snapshot.pawnIndex != historyPawnIndex) {
        panelFrame.history.Clear();
        shotTracker.Clear();
        heldShots = 0;
        heldUnreadShots.clear();
        frameUnreadShots.clear();
        frameSpectatedGap = false;
        lastTickLimitTick = -1;
        historySteamId = snapshot.steamId;
        historyPawnIndex = snapshot.pawnIndex;
        panelTick = -1;
        RequestGraphRestore();
    }
    // After a seek or a switch of player, the graph and the shot row start from the ticks before this one, once the
    // game has stopped fast-forwarding to it (hud_history_store.h).
    if (isGraphRestorePending && !snapshot.isSkipping) {
        isGraphRestorePending = false;
        RestoreGraph(tick);
    }

    // Shots seen on a frame that repeats its tick belong to the next tick: the network update that showed them also
    // brought that tick's speed, and the reference has them there. The CSV log writes what the panel took. Taken on
    // the repeat frame, every burst's timing was a tick off the reference (18 of 18, 3 Nov 2026).
    bool isRepeatFrame = tick == panelTick;
    // They stay held through every frame that repeats the tick: dropping them on a second repeat frame lost 11 of 55
    // shots at 165 fps (4 Nov 2026), where a tick gets 2 or 3 frames.
    int shots = snapshot.shots;
    // The shots' own time and tick: this frame's, else the held ones'.
    float shotTime = snapshot.shots > 0 ? frameShotTime : -1.f;
    float shotSimulationTime = snapshot.shots > 0 ? frameShotSimulationTime : -1.f;
    if (heldShots > 0 && tick > heldShotsTick && tick - heldShotsTick <= kHudMaxShotUpdateTicks) {
        shots += heldShots;
        heldShots = 0;
        if (snapshot.shots <= 0) {
            shotTime = heldShotTime;
            shotSimulationTime = heldShotSimulationTime;
        }
    } else if (heldShots > 0 && tick != heldShotsTick) {
        heldShots = 0;
    }
    if (shots > 0 && tick == panelTick) {
        heldShots += shots;
        heldShotsTick = tick;
        heldShotTime = shotTime;
        heldShotSimulationTime = shotSimulationTime;
        shots = 0;
    }
    snapshot.shotsTaken = shots;
    snapshot.isRepeatFrame = isRepeatFrame;

    // Ticks the game drew no frame on, between the last one drawn and this one (measurement spec G13). The decoder
    // keeps each player's keys for 64 ticks, so the lanes show what was pressed then; the graph marks them. Their speed
    // was never read.
    if (panelTick >= 0 && tick > panelTick + 1 && tick - panelTick <= kHudMaxTickJump && !snapshot.isSkipping) {
        int playerSlot = snapshot.controllerIndex - 1;
        for (int undrawn = panelTick + 1; undrawn < tick; undrawn++) {
            int keysTick = snapshot.keysTick != -1 ? snapshot.keysTick - (tick - undrawn) : -1;
            uint64_t buttons = 0;
            bool hasButtons = keysTick != -1 && HudKeysAt(playerSlot, keysTick, &buttons);
            if (!hasButtons) {
                buttons = 0;
            }
            panelFrame.history.PushUndrawn(undrawn, buttons, hasButtons);
            RetainSample(undrawn);
            HudCsvWriteUndrawnRow(undrawn, snapshot.steamId, keysTick, hasButtons, buttons);
        }
    }

    // What a CS2 update left unreadable (hud_fields.h): said in the header. A scoped gun whose scope can't be read has
    // no known limit: its state and shots are judged unknown, the way an unknown ground state is (G5), not by the
    // unscoped limit, which judged a scoped AWP shot at 50 u/s accurate before (finding 17).
    // "speed estimated" only when the demo's speed can't be read at all: the tracker also takes position changes for a
    // moment on a new pawn standing still, until it trusts the networked speed, and the header flickered with it
    // (review of 5 Nov 2026).
    const HudFieldStatus& fieldStatus = HudReadFieldStatus();
    HudFormatFieldsOff(fieldStatus, !fieldStatus.hasNetworkedSpeed || HudIsDeltaForced(), panelFrame.fieldsOff,
                       sizeof(panelFrame.fieldsOff));
    bool showsThreshold = snapshot.isWeaponKnown && snapshot.showsThreshold;
    panelFrame.isLimitUnknown = showsThreshold && HudIsLimitUnknown(fieldStatus, snapshot.hasScopedSpeed);
    panelFrame.areShotsOff = !fieldStatus.hasShots;
    // An unknown ground state stays unknown: the word, the verdicts and the curve say so (measurement spec G5).
    int judgedGround = panelFrame.isLimitUnknown ? -1 : snapshot.isOnGround;
    // A hit: the velocity modifier dropped since the tick before (hud_hits.h). The graph marks it, and an accurate
    // stretch that starts on it is the hit's, not the player's stop.
    snapshot.isHit = hitDetector.Update(tick, snapshot.pawnIndex, snapshot.isAlive, snapshot.hasVelocityModifier,
                                        snapshot.velocityModifier, snapshot.velocityModifierTick, tickInterval);
    HudPanelReading reading;
    reading.tick = tick;
    reading.speed = snapshot.velocity.speed;
    reading.showsThreshold = showsThreshold;
    reading.maxSpeed = snapshot.maxSpeed;
    reading.threshold = snapshot.threshold;
    // The pawn's own scope flag: m_weaponMode also flips for the M4A1-S silencer and the R8's alternate fire.
    reading.isScoped = snapshot.isScoped == 1;
    reading.weaponClassName = snapshot.weaponClassName;
    reading.buttons = snapshot.buttons;
    reading.hasButtons = snapshot.hasButtons;
    reading.isOnGround = judgedGround;
    reading.isHit = snapshot.isHit;
    // A hit's aim punch, for the ms over its mark: from the player's ticks (gameTicks), by the tick of the state the
    // drop was read from.
    int hitSlot = snapshot.controllerIndex - 1;
    if (snapshot.isHit && hitSlot >= 0 && hitSlot < maxPlayerSlots) {
        int hitStateTick = snapshot.velocityModifierTick >= 0 ? snapshot.velocityModifierTick : tick;
        reading.hitPunchMs = HudHitPunchMsAt(gameTicks[(size_t)hitSlot], hitStateTick);
    }
    snapshot.hitPunchMs = reading.hitPunchMs;
    // And while a hit slows the player, the panel says by how much on the tick shown.
    snapshot.shownModifier = hitDetector.ModifierAt(tick, snapshot.keysTick, tickInterval);
    reading.velocityModifier = snapshot.shownModifier;
    HudShowReading(reading, &panelTick, &panelFrame);
    // This tick's shots are judged by the limit of the tick drawn before (HudShotLimit), when it's recent enough.
    HudShotLimit tickLimit = {showsThreshold, snapshot.threshold, panelFrame.isLimitUnknown};
    // And put in bursts by that gun's recovery, at this tick's stance (hud_recovery.h).
    HudRecoveryInput tickRecovery;
    tickRecovery.itemDef = snapshot.weaponItemDef;
    tickRecovery.weaponMode = (int8_t)HudFireMode(snapshot.weaponMode);
    tickRecovery.isCrouched = (int8_t)snapshot.isCrouched;
    // The weapon held on the tick, for Rule F's events (a draw, a mode change): the demo's reading of the tick shown
    // (gameTicks), as the history file has it, nothing held unknown; the panel's weapon can show a switch a tick early
    // (finding 8). Without that tick the panel's, known when a gun or a def was read, as in the game's ticks.
    int playerSlot = snapshot.controllerIndex - 1;
    const HudGameTick* shownState = playerSlot >= 0 && playerSlot < maxPlayerSlots && shownTick >= 0
                                        ? gameTicks[(size_t)playerSlot].At(shownTick)
                                        : nullptr;
    if (shownState != nullptr) {
        tickRecovery.heldItemDef = shownState->itemDef;
        tickRecovery.heldModeIndex = shownState->modeIndex;
    } else if (snapshot.weaponItemDef != 0 || snapshot.weaponDefinitionIndex > 0) {
        const HudWeaponSpeed* held = FindHudWeapon(snapshot.weaponItemDef);
        tickRecovery.heldItemDef =
            snapshot.weaponItemDef != 0 ? snapshot.weaponItemDef : (uint16_t)snapshot.weaponDefinitionIndex;
        tickRecovery.heldModeIndex = HudIsGameModeKnown(held, snapshot.weaponMode, snapshot.isScoped)
                                         ? (int8_t)HudGameModeIndex(held, snapshot.modeIndex)
                                         : (int8_t)-1;
    }
    if (tick != lastTickLimitTick) {
        bool isRecent =
            lastTickLimitTick >= 0 && tick > lastTickLimitTick && tick - lastTickLimitTick <= kHudMaxShotUpdateTicks;
        snapshot.shotLimit = isRecent ? lastTickLimit : tickLimit;
        snapshot.shotRecovery = HudShotRecovery(isRecent ? &lastTickRecovery : nullptr, tickRecovery);
        lastTickLimit = tickLimit;
        lastTickRecovery = tickRecovery;
        lastTickLimitTick = tick;
    }
    const HudWeaponSpeed* shotWeapon =
        snapshot.shotRecovery.itemDef != 0 ? FindHudWeapon(snapshot.shotRecovery.itemDef) : nullptr;
    int shotWindowTicks = HudRecoveryWindowTicks(shotWeapon, tickInterval);
    // Kept for a later seek back or a switch back to this player (hud_history_store.h), with the shot tracker's calls.
    if (HudTickRecord* record = RetainSample(tick)) {
        // From the tick's first frame, as its sample (HudSpeedHistory::Store).
        if (record->shownTick < 0) {
            record->isNetworked = snapshot.velocity.source == HudSpeedSource::Networked;
            record->timeScale = snapshot.isSkipping ? 0.f : snapshot.timeScale;
            record->shownTick = IsShownTickTheSnapshots() ? shownTick : -1;
            record->limit = tickLimit;
            record->gun = tickRecovery;
        }
    }
    if (frameSpectatedGap) {
        HudTrackerCall gap;
        gap.kind = HudTrackerCallKind::Gap;
        ApplyCall(tick, gap);
    }
    shotTracker.SetTickInterval(tickInterval);
    // This tick's shots by the game's own record of them (hud_game_shot.h): their tick in the simulation time's
    // numbering (the record's and the readings'), from the last shot time; without one, the tick shown.
    int shotTick = shotSimulationTime >= 0.f ? HudSimulationTick(shotSimulationTime, tickInterval) : shownTick;
    HudShotGame game;
    HudFactsSource factsSource = HudFactsSource::Live;
    bool hasGame = shots > 0 && snapshot.shotLimit.hasThreshold;
    if (hasGame) {
        game = JudgeShot(playerSlot, snapshot.pawnIndex, snapshot.shotRecovery.itemDef, shotTick, shotTime,
                         snapshot.steamId, snapshot.controllerIndex, &factsSource);
    }
    HudTrackerCall update;
    update.kind = HudTrackerCallKind::Update;
    update.tick = tick;
    update.speed = snapshot.velocity.speed;
    update.threshold = snapshot.threshold;
    update.hasThreshold = panelFrame.showsThreshold;
    update.isOnGround = (int8_t)judgedGround;
    update.shots = shots;
    update.shotLimit = snapshot.shotLimit;
    update.isHit = snapshot.isHit;
    update.recovery = snapshot.shotRecovery;
    update.hasGame = hasGame;
    update.game = game;
    ApplyCall(tick, update);
    panelFrame.shots = shotTracker;
    uint64_t player = HudPlayerKey(snapshot.steamId, snapshot.controllerIndex);
    snapshot.hasShotAdded = false;
    snapshot.shotCauseMs = -1;
    if (shots > 0 && snapshot.shotLimit.hasThreshold) {
        // As the shot row judged them: the game's record, RECOVERING included (HudShotTracker::LastAdded).
        const HudJudgedShot& added = shotTracker.LastAdded();
        snapshot.hasShotAdded = true;
        snapshot.shotAdded = added;
        snapshot.shotCauseMs = added.freshTicks >= 0 ? (int)std::lround(added.freshTicks * tickInterval * 1000.f) : -1;
        HudShotRow row;
        row.shots = shots;
        row.speed = snapshot.velocity.speed;
        row.threshold =
            game.hasThreshold && !snapshot.shotLimit.isUnknown ? game.threshold : snapshot.shotLimit.threshold;
        row.isOnGround = snapshot.isOnGround;
        row.source = "watched";
        row.lastShotTime = shotTime;
        row.simulationTime = shotSimulationTime;
        NoteRowShot(player, added, game.hasRecord, TallyTick(shotSimulationTime >= 0.f ? shotTick : -1, tick),
                    shotWindowTicks, factsSource, row);
    }
    snapshot.shotList[0] = '\0';
    auto listShot = [&](int shotTick, HudShotVerdict verdict, int count) {
        for (int i = 0; i < count; i++) {
            size_t used = strlen(snapshot.shotList);
            snprintf(snapshot.shotList + used, sizeof(snapshot.shotList) - used, "%d:%s ", shotTick,
                     HudShotVerdictName(verdict));
        }
    };
    if (snapshot.hasShotAdded) {
        listShot(tick, snapshot.shotAdded.verdict, shots);
    }
    // Shots on ticks the game didn't read (G15): placed on their own tick. The update's newest tick is this frame's,
    // or the next one on a frame that repeats its tick (as for the shots above), so those wait for it.
    for (UnreadShot& unread : frameUnreadShots) {
        unread.tick = (isRepeatFrame ? tick + 1 : tick) - unread.ticksBefore;
        if (panelFrame.isLimitUnknown) {
            unread.verdict = HudShotVerdict::Unknown;  // judged by the unscoped limit otherwise
        }
        heldUnreadShots.push_back(unread);
    }
    frameUnreadShots.clear();
    if (!isRepeatFrame) {
        for (const UnreadShot& unread : heldUnreadShots) {
            // By the game's record too, when the readings have the shot's tick (hud_game_shot.h).
            int unreadTick = HudSimulationTick(unread.simulationTime, tickInterval);
            uint16_t unreadGun = unread.itemDef != 0 ? unread.itemDef : snapshot.shotRecovery.itemDef;
            int unreadMode = unread.itemDef != 0 ? unread.weaponMode : snapshot.shotRecovery.weaponMode;
            HudFactsSource unreadFacts = unread.factsSource;
            HudShotGame unreadGame =
                unread.hasGame ? unread.game
                               : JudgeShot(playerSlot, snapshot.pawnIndex, unreadGun, unreadTick, unread.lastShotTime,
                                           snapshot.steamId, snapshot.controllerIndex, &unreadFacts);
            HudTrackerCall added;
            added.kind = HudTrackerCallKind::AddShot;
            added.tick = unread.tick;
            added.speed = unread.speed;
            added.threshold = unread.threshold;
            added.verdict = unread.verdict;
            added.shots = unread.shots;
            added.isTickRead = unread.isTickRead;
            added.recovery = snapshot.shotRecovery;
            added.recovery.itemDef = unreadGun;
            added.recovery.weaponMode = (int8_t)unreadMode;
            added.hasGame = true;
            added.game = unreadGame;
            ApplyCall(tick, added);
            const HudJudgedShot& judged = shotTracker.LastAdded();
            listShot(unread.tick, judged.verdict, unread.shots);
            HudShotRow row;
            row.shots = unread.shots;
            row.speed = unread.isTickRead ? unread.speed : -1.f;
            row.threshold = unread.threshold;
            row.isOnGround = -1;
            row.source = unread.hasGame ? "record" : "watched";
            row.lastShotTime = unread.lastShotTime;
            row.simulationTime = unread.simulationTime;
            row.isTickRead = unread.isTickRead;
            NoteRowShot(player, judged, unreadGame.hasRecord, TallyTick(unreadTick, unread.tick), shotWindowTicks,
                        unreadFacts, row);
        }
        heldUnreadShots.clear();
        panelFrame.shots = shotTracker;
    }
    snapshot.round = gameRound.number;
    snapshot.firstShots = firstShotTally.Count(player, tick, gameRound.number, gameRound.isWarmup);
    panelFrame.tickInterval = tickInterval;
    panelFrame.tickFraction = tickClock.Fraction();
    NoteShownForLogs();
    DumpGraph(tick);
    HudPublishPanelFrame(PlayerClockFrame(tick));
}

// Where the update time goes, reported with the cost log.
enum HudSection { SectionEntitySystem, SectionSpectated, SectionLogs, SectionPublish, SectionCount };
static double sectionMicroseconds[SectionCount] = {};

struct SectionTimer {
    HudSection section;
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    ~SectionTimer() {
        sectionMicroseconds[section] +=
            std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
    }
};

// What places one pawn's shots of an update on their own ticks (HudShotUpdate): the shot counted before the update and
// the weapon's cycle. isOneWeapon false: the weapon put away and the active one both fired, each keeping only its
// newest time, so the shots go on the newest one's tick, as before.
struct ShotPlacement {
    float previousShotTime = -1.f;
    float cycle = -1.f;
    bool isOneWeapon = true;
};

// One pawn's shots at this network update, from its active weapon's magazine. A shot fired on the tick the player
// switched weapons (to a grenade or the knife, or an AWP quick-switch) went down in the magazine of the weapon put
// away, so that one is read once more first: an AK-47 shot followed by a grenade on the same tick was lost otherwise
// (4 Nov 2026).
static int CountPawnShots(HudShotDetector& detector, uint8_t* entitySystem, int tick, int pawnIndex,
                          CEntityHandle weapon, uint32_t* firedWeapon, float* lastShotTime, ShotPlacement* placement) {
    int shots = 0;
    HudMagazineReading magazine;
    *lastShotTime = -1.f;
    *firedWeapon = weapon.ToInt();
    *placement = ShotPlacement();
    if (detector.IsFollowing(pawnIndex) && detector.Weapon() != weapon.ToInt() &&
        HudReadMagazine(entitySystem, CEntityHandle(detector.Weapon()), &magazine)) {
        uint32_t putAway = detector.Weapon();
        shots +=
            detector.Update(tick, pawnIndex, putAway, magazine.clip, magazine.hasLastShotTime, magazine.lastShotTime);
        if (shots > 0) {
            *firedWeapon = putAway;
        }
        if (shots > 0 && magazine.hasLastShotTime) {
            *lastShotTime = magazine.lastShotTime;
        }
        if (shots > 1 && magazine.hasLastShotTime) {
            placement->previousShotTime = detector.PreviousShotTime();
            placement->cycle = HudReadCycle(entitySystem, CEntityHandle(putAway), magazine.lastShotTime, tickInterval);
        }
    }
    magazine = HudMagazineReading();
    if (!HudReadMagazine(entitySystem, weapon, &magazine)) {
        detector.Reset();
        return shots;
    }
    int current = detector.Update(tick, pawnIndex, weapon.ToInt(), magazine.clip, magazine.hasLastShotTime,
                                  magazine.lastShotTime);
    if (current > 0 && magazine.hasLastShotTime) {
        *lastShotTime = magazine.lastShotTime;
    }
    if (current > 0) {
        if (shots > 0) {
            placement->isOneWeapon = false;
        } else if (current > 1 && magazine.hasLastShotTime) {
            placement->previousShotTime = detector.PreviousShotTime();
            placement->cycle = HudReadCycle(entitySystem, weapon, magazine.lastShotTime, tickInterval);
        }
    }
    return shots + current;
}

// One shot, or several on one tick, placed on its tick or the ticks it can be on (HudShotSpan).
struct PlacedShot {
    int shots;
    float lastShotTime;  // its own: the newest's, or a cycle per later shot before it
    HudShotSpan span;
};

// A pawn's shots at this update, each on its own tick, oldest first: several in one update are a cycle or more apart
// (HudShotSpanOf). They all go on the newest one's tick when they can't be told apart (two weapons fired), and with
// more than kHudShotMarkers (a state jump the detector let through).
static std::vector<PlacedShot> PlaceShots(int shots, float lastShotTime, const ShotPlacement& placement,
                                          int tickWithout, int playerSlot) {
    HudShotUpdate update;
    update.shots = shots;
    update.newestTime = lastShotTime;
    update.cycle = placement.cycle;
    update.previousTime = placement.previousShotTime;
    update.tickWithout = tickWithout;
    std::vector<PlacedShot> placed;
    if (shots <= 1 || !placement.isOneWeapon || shots > kHudShotMarkers) {
        placed.push_back({shots, lastShotTime, HudShotSpanOf(update, shots - 1, tickInterval)});
        return placed;
    }
    HudReadFireTicks(playerSlot, HudShotTickFromTime(lastShotTime, tickInterval, tickWithout), &update);
    for (int i = 0; i < shots; i++) {
        int later = shots - 1 - i;
        float time = placement.cycle > 0.f ? lastShotTime - later * placement.cycle : lastShotTime;
        placed.push_back({1, time, HudShotSpanOf(update, i, tickInterval)});
    }
    return placed;
}

// The verdict of a shot on one of ticks first..last from the readings around each (HudShotVerdictBetween): the one
// they all give, else unknown. before and after: the readings around `tick`. False when those aren't kept.
static bool VerdictOverTicks(const HudStateHistory& states, int tick, int first, int last, int playerSlot,
                             HudShotVerdict* verdict, HudStateSample* before, HudStateSample* after) {
    if (!states.Around(tick, before, after) || after->tick - before->tick > kHudTickBits) {
        return false;
    }
    *verdict = HudShotVerdict::Unknown;
    bool isFirst = true;
    for (int t = first; t <= last; t++) {
        HudStateSample b, a;
        if (!states.Around(t, &b, &a) || a.tick - b.tick > kHudTickBits) {
            *verdict = HudShotVerdict::Unknown;
            return true;
        }
        HudShotVerdict v = HudShotVerdictBetween(b, a, t, HudMovementTicks(playerSlot, b.tick, a.tick));
        if (!isFirst && v != *verdict) {
            *verdict = HudShotVerdict::Unknown;
            return true;
        }
        *verdict = v;
        isFirst = false;
    }
    return true;
}

// Where a shot seen at this update was fired, from the weapon's last shot time: how many ticks before the newest
// reading, with the readings around it. -1 when the game reads tick by tick, so the frame's own reading judges it as
// before G15 (the usual case at 1x and 64 fps and up), or when the readings kept don't hold it.
static int TicksBeforeReading(const HudStateHistory& states, float lastShotTime, HudStateSample* before,
                              HudStateSample* after) {
    const HudStateSample* newest = states.Newest();
    if (newest == NULL || lastShotTime < 0.f) {
        return -1;
    }
    int shotTick = HudShotTickFromTime(lastShotTime, tickInterval);
    if (states.IsTickByTick() || !states.Around(shotTick, before, after) || after->tick - before->tick > kHudTickBits) {
        return -1;
    }
    return newest->tick - shotTick;
}

// The spectated player's shots at this network update, queued for the frame that shows their tick. Counted as soon as
// the magazine showed them, a shot that TrueView predicted went on the frame before its tick, with that tick's speed
// (one verdict in 10 wrong on FURIA vs NaVi, 4 Nov 2026); held this way, it gets the frame the demo's own state is
// shown on, as with TrueView off.
static void CountShots(uint8_t* entitySystem, CEntityHandle weaponHandle) {
    auto engine = GetEngine();
    auto demo = engine != NULL ? engine->GetDemoPlayer() : NULL;
    if (demo == NULL) {
        shotDetector.Reset();
        queuedShots.clear();
        return;
    }
    float lastShotTime = -1.f;
    uint32_t firedWeapon = 0;
    ShotPlacement placement;
    int shots = CountPawnShots(shotDetector, entitySystem, demo->GetDemoTick(), snapshot.pawnIndex, weaponHandle,
                               &firedWeapon, &lastShotTime, &placement);

    const HudStateSample* newest = spectatedStates.Newest();
    // The reading before this one, of the same weapon: without this update's shots. Not while TrueView runs the state
    // ahead, when the pawn's time can lead its weapon's by a tick (finding 22).
    int tickWithout = -1;
    bool isStateAhead = HudIsStateAhead();
    if (!isStateAhead && previousReadingPawnIndex == snapshot.pawnIndex && previousReadingWeapon == firedWeapon) {
        tickWithout = previousReadingTick;
    }
    previousReadingTick = newest != NULL ? newest->tick : -1;
    previousReadingPawnIndex = snapshot.pawnIndex;
    previousReadingWeapon = weaponHandle.ToInt();
    if (shots <= 0) {
        return;
    }
    if (lastShotTime < 0.f) {
        // The field isn't readable: the frame's tick, as before G15. Any tick since the reading before claims a record.
        int newestTick = newest != NULL ? newest->tick : HudSpectatedNewestTick();
        fireBullets.NoteDetected(snapshot.pawnIndex,
                                 tickWithout >= 0 ? tickWithout + 1 : newestTick - kHudMaxShotUpdateTicks, newestTick);
        pendingShots += shots;
        pendingShotTime = -1.f;
        pendingShotSimulationTime = newest != NULL ? (float)newest->tick * tickInterval : -1.f;
        return;
    }
    // Its tick from the last shot time: the reference's on every one of 343 shots (MM, FACEIT and 5 pro maps, 1x and
    // 4x, TrueView on and off, 4 Nov 2026), the reading before only settling a time on a tick. The newest reading
    // without the shot, plus one, as before, put 3 in 18 a tick late with TrueView, whose pawn time can run a tick
    // ahead of its weapon, and 60 in 99 at 4x a tick early where no reading was that close.
    // Several in one update (fast playback): each on its own tick, a cycle or more before the newest (PlaceShots).
    std::vector<PlacedShot> placed =
        PlaceShots(shots, lastShotTime, placement, tickWithout, snapshot.controllerIndex - 1);
    for (size_t i = 0; i < placed.size(); i++) {
        const PlacedShot& shot = placed[i];
        queuedShots.push_back({shot.shots, shot.lastShotTime, shot.span.tick, shot.span.first, shot.span.last});
        fireBullets.NoteDetected(snapshot.pawnIndex, shot.span.first, shot.span.last);
        if (placed.size() > 1) {
            Log("HUD: shot %d of %d in one update at %.4f, tick %d (%d to %d), cycle %.4f, shot before %.4f, "
                "reading without %d",
                (int)i + 1, (int)placed.size(), shot.lastShotTime, shot.span.tick, shot.span.first, shot.span.last,
                placement.cycle, placement.previousShotTime, tickWithout);
        }
    }
}

// The queued shots whose tick this frame shows (shownTick, the keys' tick): on it, judged by this frame's reading, as
// any shot; behind it (ticks the game drew no frame for, fast playback), from the readings around it, only when they
// prove it (measurement spec G15). Called once per frame, before the frame takes its shots.
static void TakeQueuedShots() {
    if (!snapshot.isValid || snapshot.isSkipping) {
        queuedShots.clear();
        return;
    }
    for (size_t i = 0; i < queuedShots.size();) {
        const QueuedShot& queued = queuedShots[i];
        if (shownTick != -1 && queued.tick > shownTick) {
            // Not shown yet; one that far ahead is from before a seek.
            if (queued.tick - shownTick > kHudMaxShotUpdateTicks) {
                queuedShots.erase(queuedShots.begin() + i);
            } else {
                i++;
            }
            continue;
        }
        int ticksBefore = shownTick != -1 ? shownTick - queued.tick : 0;
        // One of several ticks (several shots in one update): judged by the readings around each, also on this
        // frame's tick, the frame's reading being only one of them.
        bool isSpan = queued.first < queued.last;
        HudStateSample before, after;
        HudShotVerdict verdict = HudShotVerdict::Unknown;
        if ((ticksBefore > 0 || isSpan) && ticksBefore >= 0 && ticksBefore <= kMaxShotTicksBehind &&
            VerdictOverTicks(spectatedStates, queued.tick, queued.first, queued.last, snapshot.controllerIndex - 1,
                             &verdict, &before, &after)) {
            // Not a gun on either side (the Zeus): no limit, ignored as on the frame path.
            if (before.limit.hasThreshold || after.limit.hasThreshold) {
                UnreadShot unread;
                unread.ticksBefore = ticksBefore;
                unread.tick = 0;
                unread.verdict = verdict;
                unread.shots = queued.shots;
                unread.speed = after.speed;
                unread.threshold = before.limit.hasThreshold ? before.limit.threshold : after.limit.threshold;
                unread.isTickRead = !isSpan && queued.tick == after.tick;
                unread.lastShotTime = queued.lastShotTime;
                unread.simulationTime = (float)queued.tick * tickInterval;
                pendingUnreadShots.push_back(unread);
            }
        } else if (isSpan && ticksBefore >= 0 && ticksBefore <= kMaxShotTicksBehind) {
            // No readings around it: not this frame's to judge either, it may be another tick's.
            if (lastTickLimit.hasThreshold) {
                UnreadShot unread = {};
                unread.ticksBefore = ticksBefore;
                unread.verdict = HudShotVerdict::Unknown;
                unread.shots = queued.shots;
                unread.speed = -1.f;
                unread.threshold = lastTickLimit.threshold;
                unread.isTickRead = false;
                unread.lastShotTime = queued.lastShotTime;
                unread.simulationTime = (float)queued.tick * tickInterval;
                pendingUnreadShots.push_back(unread);
            }
        } else if (ticksBefore <= kMaxShotTicksBehind) {
            // On this frame's tick, or no readings around it: this frame takes it.
            pendingShots += queued.shots;
            pendingShotTime = queued.lastShotTime;
            pendingShotSimulationTime = (float)queued.tick * tickInterval;
        }
        queuedShots.erase(queuedShots.begin() + i);
    }
}

// Every other player's shots at this network update, for the first-shot tally (measurement spec G12). The magazine as
// for the spectated player (hud_shots.h); a pawn is read in full only when its magazine went down. Their speed is the
// networked one, read here, before the next frame start reads it for the spectated player, and their ground state is
// what the demo sent: TrueView only re-simulates the spectated pawn.
// newestOtherTick: the newest simulation tick among the players not spectated (-1 none), which TrueView doesn't run
// ahead: a reading of the spectated player past it is TrueView's prediction, not the demo's, and the shot rules' ticks
// (gameTicks) take only the demo's.
static void CountOtherPlayersShots(uint8_t* entitySystem, int newestOtherTick) {
    auto engine = GetEngine();
    auto demo = engine != NULL ? engine->GetDemoPlayer() : NULL;
    if (demo == NULL) {
        return;
    }
    int tick = demo->GetDemoTick();
    // Fast-forwarding isn't watched (as for the spectated player): the magazines are followed, the shots dropped.
    bool isSkipping = demo->IsSkipping();

    PlayerController controllers[maxPlayerSlots];
    int count = ListPlayerControllers(controllers, maxPlayerSlots);
    for (int i = 0; i < count; i++) {
        const PlayerController& controller = controllers[i];
        int slot = controller.entityIndex - 1;
        if (controller.isHltv || slot < 0 || slot >= maxPlayerSlots) {
            continue;
        }
        OtherPlayer& other = otherPlayers[slot];
        HudShotDetector& detector = other.detector;
        CEntityIdentity* identity = FindPlayerController(controller.entityIndex, controller.steamId);
        CEntityIdentity* pawnIdentity =
            identity != NULL && controller.isAlive ? HudFindPawn(entitySystem, identity) : NULL;
        int pawnIndex = pawnIdentity != NULL ? pawnIdentity->GetEntityIndex().Get() : 0;
        if (pawnIdentity == NULL) {
            other = OtherPlayer();
            otherClockDead[(size_t)slot] = true;
            continue;
        }
        HudRecoveryClock& clock = otherClocks[(size_t)slot];
        if (otherClockDead[(size_t)slot]) {
            clock.Clear();
            otherClockDead[(size_t)slot] = false;
        }
        // The spectated player's shots come from the shot row, from the update after the camera switched to them: its
        // detector takes the first reading of a new pawn as the baseline, so a shot in that update was nobody's (MM_1
        // at 4x: a USP shot on the update the camera went from a dead player to the shooter, and the first-shot count
        // one burst short for the rest of the round, 4 Nov 2026). So every pawn is followed here, the spectated one
        // too, and its shots kept on that first update only; one the camera leaves goes on from its own baseline.
        bool isSpectatedPawn = pawnIndex == snapshot.pawnIndex;
        bool keepsShots = !isSpectatedPawn || !other.isSpectated;
        other.isSpectated = isSpectatedPawn;

        const uint8_t* pawn = (const uint8_t*)pawnIdentity->m_pInstance;
        CEntityHandle weaponHandle;
        if (!HudReadActiveWeaponHandle(pawn, &weaponHandle)) {
            other = OtherPlayer();
            continue;
        }
        uint32_t firedWeapon = 0;
        float lastShotTime = -1.f;
        ShotPlacement placement;
        int shots = CountPawnShots(detector, entitySystem, tick, pawnIndex, weaponHandle, &firedWeapon, &lastShotTime,
                                   &placement);

        // The mode and scope now, for the next update's shots (cheap: two fields).
        uint32_t previousWeapon = other.weapon;
        int previousMode = other.weaponMode;
        int previousScoped = other.isScoped;
        CEntityIdentity* weaponIdentity = GetEntityIdentity(entitySystem, weaponHandle.GetEntryIndex());
        other.weapon = weaponHandle.ToInt();
        other.weaponMode = weaponIdentity != NULL ? HudReadWeaponMode((const uint8_t*)weaponIdentity->m_pInstance) : -1;
        other.isScoped = HudReadIsScoped(pawn);
        // The reading before this one: without this update's shots (no TrueView for players not spectated).
        const HudStateSample* previous = other.states.Newest();
        int tickWithout = previous != NULL && previousWeapon == firedWeapon ? previous->tick : -1;
        HudGameTick gameTick;
        HudStateSample sample =
            HudReadStateSample(entitySystem, pawn, weaponHandle, tickInterval, isNetworkedVelocityTrusted, &gameTick);
        other.states.Push(sample);
        bool isPredicted = isSpectatedPawn && newestOtherTick >= 0 && sample.tick > newestOtherTick;
        if (sample.isValid && !isPredicted) {
            gameTicks[(size_t)slot].Note(gameTick);
        }
        // The burst rule's clock: the shots of a spectated stretch go through the shot row's, and fast-forwarding
        // drops them, so after either the clock starts over. Rule F's events come from the same ticks.
        // A reading the history skipped (a few ticks back) isn't noted: the newest one's state stands.
        const HudStateSample* sampled = other.states.Newest();
        if (isSkipping || !keepsShots) {
            clock.Clear();
        } else if (sample.isValid && sampled != NULL && sampled->tick == sample.tick) {
            HudTickState state;
            state.isCrouched = (int8_t)sample.isCrouched;
            state.isOnGround = gameTick.isOnGround;
            state.heldItemDef = gameTick.itemDef;
            state.heldModeIndex = gameTick.modeIndex;
            clock.Note(sample.tick, state);
        }
        if (shots <= 0 || isSkipping || !keepsShots) {
            continue;
        }

        HudPawnReading reading;
        if (!HudReadPawn(entitySystem, identity, &reading)) {
            continue;
        }
        // Judged by the weapon that fired, with its mode and scope as they were before the shot.
        HudPawnReading fired = reading;
        if (firedWeapon != weaponHandle.ToInt()) {
            HudReadWeaponAt(entitySystem, CEntityHandle(firedWeapon), &fired);
        }
        if (previousWeapon == firedWeapon) {
            fired.weaponMode = previousMode;
            fired.isScoped = previousScoped;
        }
        HudWeaponLimit limit = HudLimitOf(fired);
        if (!limit.showsThreshold) {
            continue;
        }
        bool isLimitUnknown =
            fired.weapon != NULL &&
            HudIsLimitUnknown(HudReadFieldStatus(), fired.weapon->maxSpeedScoped != fired.weapon->maxSpeedUnscoped);
        float speed = -1.f;
        if (reading.hasServerVelocity && isNetworkedVelocityTrusted) {
            speed = HudHorizontalSpeed(reading.serverVelocity[0], reading.serverVelocity[1]);
        }
        HudShotVerdict verdict =
            speed >= 0.f ? HudShotVerdictFor(speed, limit.threshold, reading.isOnGround) : HudShotVerdict::Unknown;
        // A shot on a tick the game didn't read, or after skipped ticks (G15): judged from the readings around it.
        HudStateSample before, after;
        int ticksBefore = TicksBeforeReading(other.states, lastShotTime, &before, &after);
        bool isTickRead = true;
        if (ticksBefore >= 0) {
            int shotTick = other.states.Newest()->tick - ticksBefore;
            verdict = HudShotVerdictBetween(before, after, shotTick, HudMovementTicks(slot, before.tick, after.tick));
            isTickRead = shotTick == after.tick;
            speed = isTickRead ? after.speed : -1.f;
        }

        // Several in one update (fast playback): each on its own tick (PlaceShots), the earlier ones judged by the
        // readings around every tick they can be on.
        std::vector<PlacedShot> placed;
        if (lastShotTime >= 0.f) {
            placed = PlaceShots(shots, lastShotTime, placement, tickWithout, slot);
        } else {
            placed.push_back({shots, lastShotTime, {-1, -1, -1}});
        }
        const HudStateSample* newest = other.states.Newest();
        // They claim their records: those aren't record-only shots (RecordOnlyShots). Without the shots' ticks, every
        // tick since the reading before.
        for (const PlacedShot& shot : placed) {
            if (shot.span.tick >= 0) {
                fireBullets.NoteDetected(pawnIndex, shot.span.first, shot.span.last);
            } else if (newest != NULL) {
                int from = tickWithout >= 0 ? tickWithout + 1 : newest->tick - kHudMaxShotUpdateTicks;
                fireBullets.NoteDetected(pawnIndex, from, newest->tick);
            }
        }
        for (size_t shotIndex = 0; shotIndex < placed.size(); shotIndex++) {
            const PlacedShot& shot = placed[shotIndex];
            PendingOtherShot pending;
            pending.ticksBefore = ticksBefore > 0 ? ticksBefore : 0;
            pending.verdict = verdict;
            pending.row.isTickRead = isTickRead;
            pending.row.speed = speed;
            if (shotIndex + 1 < placed.size()) {
                HudShotVerdict spanVerdict = HudShotVerdict::Unknown;
                HudStateSample spanBefore, spanAfter;
                bool hasReadings =
                    newest != NULL && VerdictOverTicks(other.states, shot.span.tick, shot.span.first, shot.span.last,
                                                       slot, &spanVerdict, &spanBefore, &spanAfter);
                pending.verdict = hasReadings ? spanVerdict : HudShotVerdict::Unknown;
                pending.row.isTickRead =
                    hasReadings && shot.span.first == shot.span.last && shot.span.tick == spanAfter.tick;
                pending.row.speed = pending.row.isTickRead ? spanAfter.speed : -1.f;
                pending.ticksBefore =
                    newest != NULL && newest->tick > shot.span.tick ? newest->tick - shot.span.tick : 0;
            }
            pending.player = HudPlayerKey(controller.steamId, controller.entityIndex);
            pending.row.steamId = controller.steamId;
            pending.row.shots = shot.shots;
            pending.row.threshold = limit.threshold;
            pending.row.isOnGround = reading.isOnGround;
            pending.row.source = "background";
            pending.row.lastShotTime = shot.lastShotTime;
            pending.row.simulationTime = reading.hasSimulationTime ? reading.simulationTime : -1.f;
            pending.shotTick = shot.span.tick;
            int clockTick = shot.span.tick >= 0 ? shot.span.tick : newest != NULL ? newest->tick : tick;
            // Rule V and P by the game's record of the shot (hud_game_shot.h): not for a shot of several ticks it can
            // be on (several in one update), whose tick isn't known.
            HudShotGame game;
            HudFactsSource factsSource = HudFactsSource::Live;
            bool isOneTick = shot.span.tick >= 0 && shot.span.first == shot.span.last;
            if (isOneTick && fired.weapon != NULL) {
                game = JudgeShot(slot, pawnIndex, fired.weapon->itemDefinitionIndex, shot.span.tick, shot.lastShotTime,
                                 controller.steamId, controller.entityIndex, &factsSource);
            }
            pending.row.facts = HudFactsSourceName(factsSource);
            // With the record, the limit of the mode it fired in, for a shot judged by this reading (one judged from
            // the readings around it keeps theirs); a scoped gun whose scope can't be read has none, as for the
            // spectated player (finding 49).
            bool isThisReading = ticksBefore < 0 && shotIndex + 1 == placed.size();
            if (isLimitUnknown) {
                pending.verdict = HudShotVerdict::Unknown;
            } else if (game.hasThreshold && isThisReading && speed >= 0.f) {
                pending.verdict = HudShotVerdictFor(speed, game.threshold, reading.isOnGround);
                pending.row.threshold = game.threshold;
            }
            HudJudgedShot judged =
                HudJudgeBurstShot(clock, clockTick, pending.verdict, fired.weapon, HudFireMode(fired.weaponMode),
                                  shot.shots, tickInterval, &game, &pending.start);
            NoteTallyShot(pending, judged, game);
            pending.windowTicks = HudRecoveryWindowTicks(fired.weapon, tickInterval);
            pendingOtherShots.push_back(pending);
        }
    }
}

// Frame start: the other players' shots go with this frame's tick, like the spectated player's: the network update
// that showed them brought this tick. Taken at the update's own demo tick, every one was a tick before the reference
// (96 of 96, 4 Nov 2026), while the shot row's were all on it. A frame that repeats its tick holds them for the next.
static void RecordOtherPlayersShots(uint8_t* entitySystem, int tick) {
    if (pendingOtherShots.empty() || tick == otherShotsFrameTick) {
        otherShotsFrameTick = tick;
        return;
    }
    otherShotsFrameTick = tick;
    // On the tick of the frame by how far the shot is behind the tick it shows, as the shot row's: a player's state
    // can come a tick behind the others' (1 shot in 134 filed a tick late on Cache, 4 Nov 2026).
    int frameShownTick = -1;
    if (!HudReadShownTick(entitySystem, snapshot.pawnIndex, HudPawnReading(), tickInterval, &frameShownTick)) {
        frameShownTick = -1;
    }
    for (PendingOtherShot& pending : pendingOtherShots) {
        if (pending.shotTick >= 0 && frameShownTick >= pending.shotTick &&
            frameShownTick - pending.shotTick <= kMaxShotTicksBehind) {
            pending.ticksBefore = frameShownTick - pending.shotTick;
        }
        int tallyTick = TallyTick(pending.shotTick, tick - pending.ticksBefore);
        HudTallyRecord record = firstShotTally.Record(pending.player, tallyTick, gameRound.number, pending.verdict,
                                                      false, pending.start, pending.windowTicks);
        pending.row.tick = tallyTick;
        pending.row.round = gameRound.number;
        pending.row.record = HudTallyRecordName(record);
        HudCsvWriteShotRow(pending.row);
    }
    pendingOtherShots.clear();
}

static bool IsDemoSkipping() {
    auto engine = GetEngine();
    auto demo = engine != NULL ? engine->GetDemoPlayer() : NULL;
    return demo == NULL || demo->IsSkipping();
}

// Shots only their record has (hud_fire_bullets.h): one fired on the tick its shooter died, whose weapon is dropped in
// the same update, and a Glock burst's second and third bullets, which don't move m_fLastShotTime. The shot report,
// the history file and the shot index count them (finding 40), so watching does too: once the newest tick read is
// kHudRecordOnlyDelayTicks past a record that no shot the magazine showed claims, it's a shot, judged by Rules V, F
// and P from the shooter's ticks kept (a death-tick shot by the tick before's ground, stance and speed). The spectated
// player's go to the shot row and the tally (pendingRecordOnly), everyone else's to the tally. newestTick: the newest
// simulation tick read; isSkipping: fast-forwarding, which isn't watched.
static void RecordOnlyShots(uint8_t* entitySystem, int newestTick, bool isSkipping) {
    if (isSkipping || newestTick < 0) {
        fireBullets.SetWatchedFrom(INT_MAX);
        return;
    }
    if (fireBullets.WatchedFrom() == INT_MAX) {
        fireBullets.SetWatchedFrom(newestTick);
    }
    std::vector<HudFireBullets> records;
    fireBullets.TakeRecordOnlyShots(newestTick, &records);
    if (records.empty()) {
        return;
    }
    PlayerController controllers[maxPlayerSlots];
    int count = ListPlayerControllers(controllers, maxPlayerSlots);
    for (const HudFireBullets& record : records) {
        int pawnIndex = HudFireBulletsEntityIndex(record.player);
        const PlayerController* shooter = NULL;
        for (int i = 0; i < count && shooter == NULL; i++) {
            if (controllers[i].isHltv) {
                continue;
            }
            CEntityIdentity* identity = FindPlayerController(controllers[i].entityIndex, controllers[i].steamId);
            CEntityIdentity* pawn = identity != NULL ? HudFindPawn(entitySystem, identity) : NULL;
            if (pawn != NULL && pawn->GetEntityIndex().Get() == pawnIndex) {
                shooter = &controllers[i];
            }
        }
        const HudWeaponSpeed* weapon = record.itemDef <= 0xFFFF ? FindHudWeapon((uint16_t)record.itemDef) : NULL;
        int slot = shooter != NULL ? shooter->entityIndex - 1 : -1;
        if (shooter == NULL || slot < 0 || slot >= maxPlayerSlots || weapon == NULL ||
            !HudWeaponShowsThreshold(weapon->category)) {
            continue;
        }
        const HudGameTicks& ticks = gameTicks[(size_t)slot];
        if (ticks.At(record.tick) == NULL) {
            continue;  // the tick before the shot wasn't read for this player: not a stretch watched
        }
        bool isDying = !shooter->isAlive;
        HudLiveShot live;
        live.ticks = &ticks;
        live.shotTick = record.tick + 1;
        live.weapon = weapon;
        live.record = &record;
        live.isRecordOnly = true;
        live.isShooterDying = isDying;
        WithHistoryFile(shooter->steamId, shooter->entityIndex, &live);
        HudLiveJudgement judgement = HudJudgeLiveShot(live, tickInterval);
        CountFacts(judgement.source);
        const HudShotGame& game = judgement.game;
        int shotTick = live.shotTick;
        float speed = judgement.speed;
        float threshold = GetHudAccuracyThreshold(GetHudWeaponMaxSpeed(*weapon, game.modeIndex));
        bool isLimitUnknown =
            HudIsLimitUnknown(HudReadFieldStatus(), weapon->maxSpeedScoped != weapon->maxSpeedUnscoped);
        HudShotVerdict bySpeed = speed >= 0.f && !isLimitUnknown
                                     ? HudShotVerdictFor(speed, threshold, judgement.isOnGround)
                                     : HudShotVerdict::Unknown;
        HudShotVerdict verdict = HudRecordVerdict(&game, bySpeed);
        int weaponMode = HudFireMode(record.mode);
        bool isSpectated = pawnIndex == snapshot.pawnIndex;
        recordOnlyShots++;
        recordOnlyDying += isDying ? 1 : 0;
        if (loggedRecordOnly < 20) {
            loggedRecordOnly++;
            Log("HUD: a shot only its record has: tick %d, player %llu (pawn %d), item %u, %s%s, %s by %s", shotTick,
                (unsigned long long)shooter->steamId, pawnIndex, record.itemDef,
                isDying ? "fired on the tick the shooter died" : "no magazine shot claims it",
                isSpectated ? ", spectated" : "", HudShotVerdictName(verdict), game.isJudged ? "its record" : "speed");
        }

        if (isSpectated) {
            UnreadShot unread;
            unread.ticksBefore = 0;  // set at the frame that shows a tick after it
            unread.tick = 0;
            unread.verdict = verdict;
            unread.shots = 1;
            unread.speed = speed;
            unread.threshold = threshold;
            unread.isTickRead = speed >= 0.f;
            unread.lastShotTime = -1.f;
            unread.simulationTime = (float)shotTick * tickInterval;
            unread.hasGame = true;
            unread.game = game;
            unread.factsSource = judgement.source;
            unread.itemDef = weapon->itemDefinitionIndex;
            unread.weaponMode = weaponMode;
            pendingRecordOnly.push_back(unread);
            continue;
        }

        // Everyone else's, for the tally, with the burst rule and Rule F of the life it ends (otherClocks).
        PendingOtherShot pending;
        HudJudgedShot judged = HudJudgeBurstShot(otherClocks[(size_t)slot], shotTick, bySpeed, weapon, weaponMode, 1,
                                                 tickInterval, &game, &pending.start);
        NoteTallyShot(pending, judged, game);
        pending.windowTicks = HudRecoveryWindowTicks(weapon, tickInterval);
        pending.player = HudPlayerKey(shooter->steamId, shooter->entityIndex);
        pending.shotTick = shotTick;
        pending.ticksBefore = newestTick > shotTick ? newestTick - shotTick : 0;
        pending.row.steamId = shooter->steamId;
        pending.row.shots = 1;
        pending.row.speed = speed;
        pending.row.threshold = threshold;
        pending.row.isOnGround = judgement.isOnGround;
        pending.row.source = "record";
        pending.row.facts = HudFactsSourceName(judgement.source);
        pending.row.isTickRead = speed >= 0.f;
        pendingOtherShots.push_back(pending);
    }
}

static double networkUpdateMicroseconds = 0.0;

static void UpdateOnNetwork() {
    if (!isPlayingDemo) {
        return;
    }
    uint8_t* entitySystem = GetEntitySystem();
    if (entitySystem == NULL || !ResolveSchemaFields()) {
        return;
    }
    networkUpdates++;
    // How far the newest state moved (G15 probe), and the newest tick the spectated player's readings may have: the
    // shown tick's rule, without the fallback. TrueView runs the spectated player's state ahead (and the shot rules'
    // ticks leave those readings out). Dead pawns, spectators and SourceTV don't count: they put it up to 3 ticks
    // ahead (finding 50). With nobody else alive it's -1, and every reading of the spectated player counts as the
    // demo's.
    int newestOtherTick = -1;
    if (!HudReadShownTick(entitySystem, snapshot.pawnIndex, HudPawnReading(), tickInterval, &newestOtherTick)) {
        newestOtherTick = -1;
    }
    lastNetworkOtherTick = newestOtherTick;
    CountOtherPlayersShots(entitySystem, newestOtherTick);
    if (newestOtherTick >= 0) {
        if (lastStateTick >= 0 && newestOtherTick >= lastStateTick) {
            int step = newestOtherTick - lastStateTick;
            stateTickSteps[step < 3 ? step : 3]++;
        }
        lastStateTick = newestOtherTick;
    }
    if (snapshot.pawnIndex <= 0) {
        RecordOnlyShots(entitySystem, newestOtherTick, IsDemoSkipping());
        return;
    }
    CEntityIdentity* pawnIdentity = GetEntityIdentity(entitySystem, snapshot.pawnIndex);
    const uint8_t* pawn = pawnIdentity != NULL && IsPlausiblePointer(pawnIdentity->m_pInstance)
                              ? (const uint8_t*)pawnIdentity->m_pInstance
                              : NULL;
    CEntityHandle handle;
    if (HudCaptureSpectated(snapshot.pawnIndex, pawn, tickInterval, &handle)) {
        if (spectatedStatePawnIndex != snapshot.pawnIndex) {
            spectatedStates.Clear();
            queuedShots.clear();
            spectatedStatePawnIndex = snapshot.pawnIndex;
        }
        spectatedStates.Push(HudReadStateSample(entitySystem, pawn, handle, tickInterval, isNetworkedVelocityTrusted));
        CountShots(entitySystem, handle);
    } else {
        spectatedStates.Clear();
        queuedShots.clear();
        shotDetector.Reset();
    }

    // After every shot the magazines showed at this update has claimed its record.
    RecordOnlyShots(entitySystem, newestOtherTick >= 0 ? newestOtherTick : HudSpectatedNewestTick(), IsDemoSkipping());
}

// hud-drawn.csv (HudDrawnRow): the frame's start as UpdateSpectated left it, and the network updates since.
static HudDrawnRow drawnStart;
static int drawnFrame = 0;

void HudOnNetworkUpdate() {
    drawnStart.networkUpdates++;
    auto start = std::chrono::steady_clock::now();
    UpdateOnNetwork();
    networkUpdateMicroseconds +=
        std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
}

// The frame's start for hud-drawn.csv, once the spectated player is read. A frame that doesn't get here writes no row.
static void NoteDrawnStart() {
    if (!HudCsvIsDrawnLogOn() || !snapshot.isValid) {
        return;
    }
    drawnStart.frame = drawnFrame;
    drawnStart.tick = snapshot.tick;
    drawnStart.isPaused = snapshot.isPaused;
    drawnStart.timeScale = snapshot.timeScale;
    drawnStart.isSkipping = snapshot.isSkipping;
    drawnStart.steamId = snapshot.steamId;
    drawnStart.startShownTick = snapshot.keysTick;
    memcpy(drawnStart.startPosition, snapshot.position, sizeof(drawnStart.startPosition));
    drawnStart.hasStartSimulationTime = snapshot.hasSimulationTime;
    drawnStart.startSimulationTime = snapshot.simulationTime;
    drawnStart.startCommandTick = HudKeysLatestTick(snapshot.controllerIndex - 1);
}

void HudOnRenderStart() {
    if (!isPlayingDemo || drawnStart.frame == 0 || !HudCsvIsDrawnLogOn()) {
        return;
    }
    SpectatedPlayer spectated;
    uint8_t* entitySystem = GetEntitySystem();
    if (entitySystem == NULL || !GetSpectatedPlayer(&spectated) || spectated.steamId != drawnStart.steamId) {
        return;
    }
    CEntityIdentity* controller = FindPlayerController(spectated.controllerEntityIndex, spectated.steamId);
    HudDrawnRow row = drawnStart;
    if (controller == NULL || !HudReadDrawn(entitySystem, controller, &row)) {
        return;
    }
    HudPawnReading own;
    own.hasSimulationTime = row.hasSimulationTime;
    own.simulationTime = row.simulationTime;
    if (!HudReadShownTick(entitySystem, row.pawnIndex, own, tickInterval, &row.shownTick)) {
        row.shownTick = -1;
    }
    row.commandTick = HudKeysLatestTick(spectated.controllerEntityIndex - 1);
    HudCsvWriteDrawnRow(row);
}

static void UpdateHud() {
    drawnStart = HudDrawnRow();
    drawnFrame++;
    HudCsvOnFrameStart();
    ShowPanelUnlessHidden();

    if (!isPlayingDemo) {
        HudClearCapture();
        hitDetector.Reset();
        shotDetector.Reset();
        pendingShots = 0;
        if (wasPlayingDemo) {
            ForgetShotsInFlight();
            velocityTracker.Reset();
            firstShotTally.Clear();
            for (OtherPlayer& other : otherPlayers) {
                other = OtherPlayer();
            }
            otherClockDead.assign(otherClockDead.size(), false);
            fireBullets.Clear();
            for (HudGameTicks& ticks : gameTicks) {
                ticks.Clear();
            }
            hasLoggedFireBullets = false;
            loggedRecordOnly = 0;
            lastTickLimitTick = -1;
            otherShotsFrameTick = -1;
            HudGameReadOnDemoStop();
            isNetworkedVelocityTrusted = false;
            // Another demo may follow: nothing kept or lined up belongs to it.
            if (retention != NULL) {
                retention->Clear();
            }
            historyAlignment = HudAlignment();
            historyAlignmentTick = -1;
            hasLoggedAlignmentFailure = false;
            HudReviewOnDemoStop();
            HudKeysReset();
            playerClock.Reset();
            fileFollower.Clear();
            HudCsvOnDemoStopped();
        }
        wasPlayingDemo = false;
        lastFrameTick = -1;
        pauseTick.Reset();
        resumeSpeed.Reset();
        wasPausedLastFrame = false;
        hasLoggedPauseStepBack = false;
        snapshot = HudSnapshot();
        PublishPanel(-1);
        return;
    }

    auto engine = GetEngine();
    auto demo = engine != NULL ? engine->GetDemoPlayer() : NULL;
    if (demo == NULL) {
        snapshot.isValid = false;
        PublishPanel(-1);
        return;
    }

    if (!wasPlayingDemo) {
        wasPlayingDemo = true;
        float demoTickInterval = demo->TicksToTime(1);
        if (demoTickInterval > 0.f && demoTickInterval < 0.1f) {
            tickInterval = demoTickInterval;
            velocityTracker.SetTickInterval(tickInterval);
        }
        Log("HUD: demo started, tick interval %.5f s, %d ticks", demoTickInterval, demo->GetTotalDemoTicks());
        HudRunDevCommands();
        HudStartFollow();
    }

    snapshot.isPaused = demo->IsPlaybackPaused();
    snapshot.timeScale = demo->GetPlaybackTimeScale();
    snapshot.isSkipping = demo->IsSkipping();
    if (KeepSlowMotionOnResume(engine)) {
        snapshot.timeScale = demo->GetPlaybackTimeScale();
    }
    int readTick = demo->GetDemoTick();
    int tick = pauseTick.Update(readTick, snapshot.isPaused, snapshot.isSkipping);
    LogPauseChanges(readTick, tick);
    HandleSeek(tick);
    snapshot.tick = tick;
    double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    frameNowSeconds = now;
    // Fast-forwarding isn't watched: no blending.
    tickClock.Update(tick, snapshot.isPaused, snapshot.isSkipping ? 1.f : snapshot.timeScale, now, tickInterval);

    uint8_t* entitySystem = NULL;
    bool hasSchema = false;
    {
        SectionTimer timer{SectionEntitySystem};
        entitySystem = GetEntitySystem();
        hasSchema = entitySystem != NULL && ResolveSchemaFields();
    }
    if (!hasSchema) {
        // A required field is missing (a CS2 update renamed it): the panel says so instead of "No player", which
        // looks the same as free-cam. The launcher reads the log line.
        if (entitySystem != NULL && AreRequiredSchemaFieldsMissing() && !hasLoggedUnreadablePlayers) {
            hasLoggedUnreadablePlayers = true;
            Log("%s%s", kHudLogFieldsOff, kHudFeaturePlayers);
        }
        snapshot.isValid = false;
        velocityTracker.Reset();
        PublishPanel(tick);
        return;
    }
    HudReadFieldStatus();  // logged once the schema is there
    gameRound = HudReadRound(entitySystem);
    if (snapshot.isSkipping) {
        firstShotTally.Break();
        pendingOtherShots.clear();
    } else {
        firstShotTally.Watch(tick, gameRound.number, gameRound.isFreezePeriod);
        RecordOtherPlayersShots(entitySystem, tick);
    }

    {
        SectionTimer timer{SectionSpectated};
        snapshot.isValid = UpdateSpectated(entitySystem, tick);
    }
    NoteDrawnStart();
    NotePlayerClock();
    if (snapshot.isValid && snapshot.velocity.source == HudSpeedSource::Networked) {
        isNetworkedVelocityTrusted = true;
    }
    if (!snapshot.isValid) {
        velocityTracker.Reset();
    }
    HudUpdateFollow(ReviewFrame());
    steadyLead.Update(snapshot.isSkipping, snapshot.timeScale, tick,
                      snapshot.isValid && shownTick != -1 && !snapshot.isPaused && IsShownTickTheSnapshots(),
                      shownTick - tick);
    // Ticks skipped: the shot row's timings around them aren't known to the tick (HudShotTracker::MarkGap). Judged on
    // the tick on screen: with TrueView the network readings jump ahead by 2 or 3 ticks all the time, and every
    // burst's timing was dropped (FURIA vs NaVi, 4 Nov 2026). A jump further than kMaxGapTicks was a seek.
    constexpr int kMaxGapTicks = 64;
    if (snapshot.isValid && shownTick != -1) {
        if (lastGapShownTick != -1 && shownTick - lastGapShownTick > 1 &&
            shownTick - lastGapShownTick <= kMaxGapTicks) {
            pendingSpectatedGap = true;
        }
        lastGapShownTick = shownTick;
    } else {
        lastGapShownTick = -1;
    }
    TakeQueuedShots();
    // The spectated player's record-only shots (RecordOnlyShots): placed on their own tick, as shots on ticks the game
    // didn't read are.
    if (snapshot.isValid && !snapshot.isSkipping && shownTick != -1) {
        for (UnreadShot& shot : pendingRecordOnly) {
            int simTick = HudSimulationTick(shot.simulationTime, tickInterval);
            if (shownTick >= simTick && shownTick - simTick <= kMaxShotTicksBehind) {
                shot.ticksBefore = shownTick - simTick;
                pendingUnreadShots.push_back(shot);
            }
        }
    }
    pendingRecordOnly.clear();
    // Shots go with the frame after the network update that showed them, the one whose speed came from that update.
    // Fast-forwarding isn't watched, so its shots are dropped.
    snapshot.shots = snapshot.isValid && !snapshot.isSkipping ? pendingShots : 0;
    snapshot.shotsTaken = 0;
    frameShotTime = pendingShotTime;
    frameShotSimulationTime = pendingShotSimulationTime;
    pendingShots = 0;
    frameUnreadShots.swap(pendingUnreadShots);
    pendingUnreadShots.clear();
    frameSpectatedGap = pendingSpectatedGap;
    pendingSpectatedGap = false;
    if (!snapshot.isValid || snapshot.isSkipping) {
        frameUnreadShots.clear();
        frameSpectatedGap = false;
    }

    {
        SectionTimer timer{SectionPublish};
        UpdateHistoryFile(tick);
        HudUpdateReview(ReviewFrame(), panelFrame);
        PublishPanel(tick);
    }
    // After the panel update, so the logs carry what the panel shows for this frame.
    SectionTimer timer{SectionLogs};
    HudCsvWriteRow(snapshot);
    HudCsvWriteFrameRow(snapshot);
    ProbeAllPlayers(entitySystem, tick);
}

const HudSnapshot& GetHudSnapshot() { return snapshot; }

// The HUD's game-thread cost, reported with the panel's render-thread cost (target: under 0.3 ms per frame together).
static double updateTotalMicroseconds = 0.0;
static double updateMaxMicroseconds = 0.0;
static int updateFrames = 0;
static std::chrono::steady_clock::time_point updateWindowStart = std::chrono::steady_clock::now();

void HudOnFrameStart() {
    HudMirrorPanelPositions();
    auto start = std::chrono::steady_clock::now();
    UpdateHud();
    auto end = std::chrono::steady_clock::now();

    if (!isPlayingDemo) {
        return;
    }
    double microseconds = std::chrono::duration<double, std::micro>(end - start).count();
    updateTotalMicroseconds += microseconds;
    updateMaxMicroseconds = microseconds > updateMaxMicroseconds ? microseconds : updateMaxMicroseconds;
    updateFrames++;
    if (std::chrono::duration<double>(end - updateWindowStart).count() >= 30.0) {
        Log("%s%.1f%s, %.1f us max over %d%s%d%s%s", kHudLogUpdateCost, updateTotalMicroseconds / updateFrames,
            kHudLogAverage, updateMaxMicroseconds, updateFrames, kHudLogFrames, HudTakeProbeFaultCount(), kHudLogProbes,
            HudCsvIsEnabled() ? " (CSV logging on)" : "");
        Log("HUD update breakdown per frame: entity system %.1f us, spectated %.1f us, logs %.1f us, publish %.1f us, "
            "network update %.1f us",
            sectionMicroseconds[SectionEntitySystem] / updateFrames,
            sectionMicroseconds[SectionSpectated] / updateFrames, sectionMicroseconds[SectionLogs] / updateFrames,
            sectionMicroseconds[SectionPublish] / updateFrames, networkUpdateMicroseconds / updateFrames);
        Log("HUD network updates: %d over %d frames; newest state moved 0 ticks %d, 1 tick %d, 2 ticks %d, 3+ ticks %d",
            networkUpdates, updateFrames, stateTickSteps[0], stateTickSteps[1], stateTickSteps[2], stateTickSteps[3]);
        Log("HUD game shots: %d FireBullets records (%d unreadable); shot row %d shots, %d with a record, %d judged by "
            "it; tally %d shots, %d with a record, %d judged by it; %d recovering; %d only from their record "
            "(%d on the tick the shooter died); facts: %d from the history file, %d live with Extra's attack time, "
            "%d live",
            fireBulletsRead, fireBulletsUnreadable, rowShotsJudged, rowShotsJoined, rowShotsByRecord, tallyShotsJudged,
            tallyShotsJoined, tallyShotsByRecord, recoveringShots, recordOnlyShots, recordOnlyDying, factsFromFile,
            factsFromExtra, factsLive);
        fireBulletsRead = fireBulletsUnreadable = 0;
        rowShotsJudged = rowShotsJoined = rowShotsByRecord = 0;
        tallyShotsJudged = tallyShotsJoined = tallyShotsByRecord = recoveringShots = 0;
        recordOnlyShots = recordOnlyDying = 0;
        factsFromFile = factsFromExtra = factsLive = 0;
        networkUpdates = 0;
        for (int& steps : stateTickSteps) {
            steps = 0;
        }
        networkUpdateMicroseconds = 0.0;
        for (double& section : sectionMicroseconds) {
            section = 0.0;
        }
        updateTotalMicroseconds = 0.0;
        updateMaxMicroseconds = 0.0;
        updateFrames = 0;
        updateWindowStart = end;
    }
}
