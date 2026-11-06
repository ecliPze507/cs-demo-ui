#include "hud_state.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>
#include <thread>
#include <vector>

#include "buttons_overlay.h"
#include "convars.h"
#include "entity2/entityidentity.h"
#include "entity_system.h"
#include "hud_csv.h"
#include "hud_fields.h"
#include "hud_fire_bullets.h"
#include "hud_follow.h"
#include "hud_game_shot.h"
#include "hud_history_file.h"
#include "hud_history_store.h"
#include "hud_hits.h"
#include "hud_keyboard.h"
#include "hud_keys.h"
#include "hud_kills.h"
#include "hud_memory_probe.h"
#include "hud_panel.h"
#include "hud_panel_model.h"
#include "hud_playback.h"
#include "hud_shot_index.h"
#include "hud_shots.h"
#include "hud_tally.h"
#include "hud_weapon.h"
#include "kill_sheet.h"
#include "log.h"
#include "memory.h"
#include "playback_overlay.h"
#include "playback_overlay_state.h"
#include "player_controllers.h"
#include "plugin.h"
#include "schema.h"

// CNetworkedQuantizedFloat isn't in the client schema. The T1 raw dump (build 14193) shows each one holding its float
// value at offset 0: m_vecServerVelocity read -144.30 at m_vecX (+0x10) and -5.98 at m_vecY (+0x18) while the pawn
// moved at about that speed. Used only when the schema doesn't give the offset.
constexpr int kQuantizedFloatValueFallbackOffset = 0;

static HudSnapshot snapshot;
static HudVelocityTracker velocityTracker;
static bool wasPlayingDemo = false;
static bool hasLoggedFields = false;
static bool hasLoggedRawVelocity = false;
static bool hasCheckedDefaultVisibility = false;
// Test T2 on current demos: HUD_DEV_FORCE_DELTA=1 hides the networked velocity from the tracker (the CSV still logs
// it), so the position fallback older demos need can be scored against it. Set by the test bench only.
static int forceDelta = -1;

static bool IsDeltaForced() {
    if (forceDelta == -1) {
        const char* value = getenv("HUD_DEV_FORCE_DELTA");
        forceDelta = value != NULL && strcmp(value, "1") == 0 ? 1 : 0;
        if (forceDelta == 1) {
            Log("HUD: networked velocity ignored (HUD_DEV_FORCE_DELTA=1), speed from position deltas only");
        }
    }
    return forceDelta == 1;
}
// Test runs: HUD_DEV_FORCE_GROUND_UNKNOWN=1 reads every ground state as unknown, as a field a CS2 update renamed would
// (measurement spec G5). Set by the test bench only.
static int forceGroundUnknown = -1;

static bool IsGroundUnknownForced() {
    if (forceGroundUnknown == -1) {
        const char* value = getenv("HUD_DEV_FORCE_GROUND_UNKNOWN");
        forceGroundUnknown = value != NULL && strcmp(value, "1") == 0 ? 1 : 0;
        if (forceGroundUnknown == 1) {
            Log("HUD: ground state read as unknown (HUD_DEV_FORCE_GROUND_UNKNOWN=1)");
        }
    }
    return forceGroundUnknown == 1;
}
static int lastFrameTick = -1;
// CS2's pause and play quirks (hud_playback.h): the pause's tick step back, logged once per pause, and the speed
// its play button drops.
static HudPauseTick pauseTick;
static bool hasLoggedPauseStepBack = false;
static bool wasPausedLastFrame = false;
static HudResumeSpeed resumeSpeed;
static float tickInterval = kHudDefaultTickInterval;
// The server tick of the snapshot on screen this frame, -1 when unknown (see ReadShownTick).
static int shownTick = -1;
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
// G15 probe: their weapon's last shot time and the pawn's simulation time at that update.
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
static std::vector<HudRecoveryClock>& otherClocks = *new std::vector<HudRecoveryClock>(maxPlayerSlots);
static std::vector<bool>& otherClockDead = *new std::vector<bool>(maxPlayerSlots, false);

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
// after them (TakeQueuedShots): simTick in the simulation time's numbering, the rest as UnreadShot's.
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

constexpr uint64_t kMovementButtons = 0x8 | 0x10 | 0x200 | 0x400;  // W, S, A, D
// On the heap, like the panel's frames: a large static the compiler put in read-only data crashed the game (finding
// 12).
static std::vector<OtherPlayer>& otherPlayers = *new std::vector<OtherPlayer>(maxPlayerSlots);

// The game's own record of every shot (hud_fire_bullets.h), from the network messages, and every player's last ticks
// as the network updates left them (hud_game_shot.h): what a shot is judged by (Rule V, F and P). By player slot.
static HudFireBulletsStore& fireBullets = *new HudFireBulletsStore();
static std::vector<HudGameTicks>& gameTicks = *new std::vector<HudGameTicks>(maxPlayerSlots);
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

void HudOnFireBulletsMessage(const uint8_t* bytes, size_t size) {
    HudFireBullets record;
    if (!HudDecodeFireBullets(bytes, size, &record)) {
        if (fireBulletsUnreadable++ == 0) {
            Log("HUD: a FireBullets record didn't decode (%zu bytes)", size);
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

// For the logs: "fb" when the game's record decided the verdict, else "speed".
static const char* VerdictSource(bool isFromRecord) { return isFromRecord ? "fb" : "speed"; }
// The spectated player's limit on the last tick drawn, for the next tick's shots (PublishPanel).
static HudShotLimit lastTickLimit;
static int lastTickLimitTick = -1;
// And its gun, for the next tick's shots' burst rule; itemDef 0: none kept (a restore), the tick's own is taken.
static HudRecoveryInput lastTickRecovery;
// The game's round counter and warmup flag (ReadRound), -1 while unknown.
static int currentRound = -1;
static bool isWarmup = false;
static bool isFreezePeriod = false;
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
    HudBurstStart start = HudBurstStart::Unknown;  // the burst rule's (OtherPlayer::recovery)
    int windowTicks = kHudFallbackBurstGapTicks;   // HudRecoveryWindowTicks of the gun
};
static std::vector<PendingOtherShot> pendingOtherShots;
static int otherShotsFrameTick = -1;

// A bot's Steam ID is 0, so bots are told apart by their slot.
static uint64_t PlayerKey(uint64_t steamId, int controllerIndex) {
    return steamId != 0 ? steamId : 0xB0700000000ULL | (uint64_t)controllerIndex;
}

// The graph after a seek or a switch of player (hud_history_store.h): what the panel took live, kept across seeks,
// and the history file the launcher has written for this demo, once it lines up with what the game shows.
// The retention is heap-allocated: a large static the compiler put in read-only data crashed the game (finding 12).
static HudRetention* retention = NULL;
// Goes up whenever the graph starts over (a seek, another player), so a tick watched again replaces its record.
static uint32_t retentionPass = 1;
static bool isGraphRestorePending = true;
static bool wasGraphRestoredThisFrame = false;
static int historyFilePollFrames = 0;
static bool hasReadHistoryFilePath = false;
static std::string historyFilePath;
static std::string historyFileError;
// How the file lines up with the shown ticks, worked out from the live ticks kept (HudAlignHistoryFile), and the tick
// it was last tried on.
static int historyAlignmentTick = -1;
static bool hasLoggedAlignmentFailure = false;
// Test runs: HUD_DEV_GRAPH_DUMPS="129780:8,131000:8" writes the graph to hud-graph.csv on the first frame of each of
// those ticks and the 7 after (HudCsvWriteGraphDump), to compare a graph rebuilt after a seek with the one watching
// left at the same tick.
struct GraphDumpRange {
    int first;
    int count;
};
static std::vector<GraphDumpRange> graphDumpRanges;
static bool hasReadGraphDumps = false;
static int lastGraphDumpTick = -1;

// The graph starts over: rebuild it from what's known about the ticks before (RestoreGraph) on the next frame watched.
static void RequestGraphRestore() {
    retentionPass++;
    isGraphRestorePending = true;
}

template <typename T>
static bool ReadAt(const void* base, int offset, T* out) {
    if (base == NULL || offset < 0) {
        return false;
    }

    const uint8_t* address = (const uint8_t*)base + offset;
    if (!IsReadableMemory(address, sizeof(T))) {
        return false;
    }

    memcpy(out, address, sizeof(T));
    return true;
}

template <typename T>
static bool ReadField(const void* base, SchemaFieldId field, T* out) {
    return ReadAt(base, GetSchemaOffset(field), out);
}

// What the HUD can read this session (hud_fields.h), worked out once the schema has been looked up.
static HudFieldStatus fieldStatus;
static bool hasLoggedUnreadablePlayers = false;

static void LogHudFields() {
    if (hasLoggedFields) {
        return;
    }
    hasLoggedFields = true;

    for (int i = FIELD_HUD_SERVER_VELOCITY; i < FIELD_COUNT; i++) {
        SchemaFieldId field = (SchemaFieldId)i;
        int offset = GetSchemaOffset(field);
        if (offset == -1) {
            Log("HUD schema: %s::%s not found", GetSchemaClassName(field), GetSchemaFieldName(field));
        } else {
            Log("HUD schema: %s::%s at %#x", GetSchemaClassName(field), GetSchemaFieldName(field), offset);
        }
    }

    auto isFound = [](SchemaFieldId field) { return GetSchemaOffset(field) != -1; };
    HudFieldsFound found;
    found.weaponServices = isFound(FIELD_HUD_WEAPON_SERVICES);
    found.activeWeapon = isFound(FIELD_HUD_ACTIVE_WEAPON);
    found.clip = isFound(FIELD_HUD_CLIP);
    found.isScoped = isFound(FIELD_HUD_IS_SCOPED);
    found.weaponMode = isFound(FIELD_HUD_WEAPON_MODE);
    found.velocityModifier = isFound(FIELD_HUD_VELOCITY_MODIFIER);
    found.groundEntity = isFound(FIELD_HUD_GROUND_ENTITY);
    found.serverVelocity = isFound(FIELD_HUD_SERVER_VELOCITY) && isFound(FIELD_HUD_VELOCITY_VECTOR_X) &&
                           isFound(FIELD_HUD_VELOCITY_VECTOR_Y);
    fieldStatus = HudFieldStatusFor(found);
    // The launcher reads this line and says it in its window (launcher/src/main.cpp).
    char line[96];
    HudFormatFieldsLog(fieldStatus, line, sizeof(line));
    Log("HUD fields: %s", line);
}

// A CNetworkVelocityVector holds three CNetworkedQuantizedFloat, each with its float value.
static bool ReadNetworkVelocity(const uint8_t* pawn, SchemaFieldId field, float out[3]) {
    int base = GetSchemaOffset(field);
    int value = GetSchemaOffset(FIELD_HUD_QUANTIZED_FLOAT_VALUE);
    if (value == -1) {
        value = kQuantizedFloatValueFallbackOffset;
    }
    int axes[3] = {GetSchemaOffset(FIELD_HUD_VELOCITY_VECTOR_X), GetSchemaOffset(FIELD_HUD_VELOCITY_VECTOR_Y),
                   GetSchemaOffset(FIELD_HUD_VELOCITY_VECTOR_Z)};
    if (base == -1 || axes[0] == -1 || axes[1] == -1 || axes[2] == -1) {
        return false;
    }

    for (int axis = 0; axis < 3; axis++) {
        if (!ReadAt(pawn, base + axes[axis] + value, &out[axis])) {
            return false;
        }
    }

    return true;
}

// For test T1: the raw bytes of both velocity fields, logged once per demo while the target moves.
static void LogRawVelocityOnce(const uint8_t* pawn, float deltaSpeed) {
    if (hasLoggedRawVelocity || deltaSpeed < 100.f) {
        return;
    }
    hasLoggedRawVelocity = true;

    const SchemaFieldId fields[] = {FIELD_HUD_SERVER_VELOCITY, FIELD_HUD_CLIENT_VELOCITY};
    for (SchemaFieldId field : fields) {
        float raw[11];
        if (!ReadAt(pawn, GetSchemaOffset(field), &raw)) {
            continue;
        }
        Log("HUD T1 raw %s (delta speed %.1f): %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f",
            GetSchemaFieldName(field), deltaSpeed, raw[0], raw[1], raw[2], raw[3], raw[4], raw[5], raw[6], raw[7],
            raw[8], raw[9], raw[10]);
    }

    // The network origin (cell coordinates), beside the rendered one, to work out its layout.
    const uint8_t* sceneNode = NULL;
    int originOffset = GetSchemaOffset(FIELD_HUD_NETWORK_ORIGIN);
    float absOrigin[3];
    uint8_t raw[72];
    if (originOffset != -1 && ReadField(pawn, FIELD_GAME_SCENE_NODE, &sceneNode) && IsPlausiblePointer(sceneNode) &&
        ReadAt(sceneNode, originOffset, &raw) && ReadField(sceneNode, FIELD_SCENE_NODE_ABS_ORIGIN, &absOrigin)) {
        float floats[18];
        uint16_t shorts[36];
        memcpy(floats, raw, sizeof(floats));
        memcpy(shorts, raw, sizeof(shorts));
        Log("HUD origin layout: cell offsets x%d y%d z%d, vec offsets x%d y%d z%d; abs origin %.3f %.3f %.3f",
            GetSchemaOffset(FIELD_HUD_ORIGIN_CELL_X), GetSchemaOffset(FIELD_HUD_ORIGIN_CELL_Y),
            GetSchemaOffset(FIELD_HUD_ORIGIN_CELL_Z), GetSchemaOffset(FIELD_HUD_ORIGIN_VEC_X),
            GetSchemaOffset(FIELD_HUD_ORIGIN_VEC_Y), GetSchemaOffset(FIELD_HUD_ORIGIN_VEC_Z), absOrigin[0],
            absOrigin[1], absOrigin[2]);
        Log("HUD origin raw floats: %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f "
            "%.3f %.3f",
            floats[0], floats[1], floats[2], floats[3], floats[4], floats[5], floats[6], floats[7], floats[8],
            floats[9], floats[10], floats[11], floats[12], floats[13], floats[14], floats[15], floats[16], floats[17]);
        Log("HUD origin raw u16: %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u", shorts[0], shorts[1],
            shorts[2], shorts[3], shorts[4], shorts[5], shorts[6], shorts[7], shorts[8], shorts[9], shorts[10],
            shorts[11], shorts[12], shorts[13], shorts[14], shorts[15], shorts[16], shorts[17]);
    }
}

static CEntityIdentity* FindPawn(uint8_t* entitySystem, const CEntityIdentity* controller) {
    // m_hPawn moves to the observer pawn while the player is dead, m_hPlayerPawn keeps the player's own pawn.
    const SchemaFieldId pawnFields[] = {FIELD_CONTROLLER_PLAYER_PAWN, FIELD_CONTROLLER_PAWN};
    for (SchemaFieldId pawnField : pawnFields) {
        CEntityHandle handle;
        if (!ReadField(controller->m_pInstance, pawnField, &handle) || !handle.IsValid()) {
            continue;
        }

        CEntityIdentity* pawn = GetEntityIdentity(entitySystem, handle.GetEntryIndex());
        if (pawn != NULL) {
            return pawn;
        }
    }

    return NULL;
}

constexpr float kMaxOriginDisagreement = 64.f;

static bool IsCloseOrigin(const float* candidate, const float* rendered) {
    for (int axis = 0; axis < 3; axis++) {
        if (!std::isfinite(candidate[axis]) || std::fabs(candidate[axis] - rendered[axis]) > kMaxOriginDisagreement) {
            return false;
        }
    }
    return true;
}

static const char* ReadDesignerName(const CEntityIdentity* identity) {
    const char* name = identity->GetClassname();
    return IsReadableMemory(name, 1) ? name : NULL;
}

// Everything read from one player's pawn and active weapon.
struct PawnReading {
    const uint8_t* pawn = NULL;
    int pawnIndex = 0;
    bool isAlive = false;
    float position[3] = {};
    bool isNetworkPosition = false;  // position is the network origin, not the rendered one
    bool hasSimulationTime = false;
    float simulationTime = 0.f;
    int interpolationFrame = -1;
    bool hasServerVelocity = false;
    float serverVelocity[3] = {};
    bool hasClientVelocity = false;
    float clientVelocity[3] = {};
    bool hasAbsVelocity = false;
    float absVelocity[3] = {};
    int isScoped = -1;
    bool hasVelocityModifier = false;
    float velocityModifier = 0.f;
    int velocityModifierTick = -1;  // the tick of the state it came from (simulation time), -1 unknown
    int isOnGround = -1;
    int isCrouched = -1;

    int weaponDefinitionIndex = -1;
    const char* designerName = NULL;
    const HudWeaponSpeed* weapon = NULL;
    int weaponMode = -1;
    bool hasAccuracyPenalty = false;
    float accuracyPenalty = 0.f;
    bool hasRecoilIndex = false;
    float recoilIndex = 0.f;
};

static bool ReadActiveWeaponHandle(const uint8_t* pawn, CEntityHandle* handle) {
    void* weaponServices = NULL;
    return ReadField(pawn, FIELD_HUD_WEAPON_SERVICES, &weaponServices) && IsPlausiblePointer(weaponServices) &&
           ReadField(weaponServices, FIELD_HUD_ACTIVE_WEAPON, handle) && handle->IsValid();
}

// TrueView re-simulates the spectated pawn from its user commands at the start of each frame, and a weapon switch can
// show there several ticks before the demo has it (up to 8 on some FACEIT demos). The frame's network update then puts
// the demo's weapon back. Read at frame start, the panel would flick to the next weapon for a frame, so the active
// weapon comes from the end of the latest network update instead (HudOnNetworkUpdate), kept for frames without one.
// There it matched the reference on every tick (docs/validation.md, finding 8). The ground state and the magazine
// (shots) are read there too, for the same reason.
static int networkWeaponPawnIndex = 0;
static CEntityHandle networkWeaponHandle;
static int networkGroundPawnIndex = 0;
static bool networkIsOnGround = false;
static int networkCrouchPawnIndex = 0;
static bool networkIsCrouched = false;
// The spectated pawn's velocity modifier, as the demo sent it: read at frame start, TrueView's re-simulation had it a
// tick early or late on 1% of ticks (hud_hits.h).
static int networkModifierPawnIndex = 0;
static float networkModifier = 1.f;
static int networkModifierTick =
    -1;  // the tick of the reading's own state: TrueView hands some over ahead (hud_hits.h)
// The spectated player's newest simulation tick at the network updates, and the last one where it went back a few
// ticks: TrueView running their state ahead of the tick on screen and back (CountShots). While it does, their ground
// state comes from their vertical speed (UpdateSpectated).
static int spectatedNewestTick = -1;
static int spectatedRollbackTick = -1;

static int ReadIsOnGround(const uint8_t* pawn) {
    CEntityHandle groundEntity;
    if (IsGroundUnknownForced() || !ReadField(pawn, FIELD_HUD_GROUND_ENTITY, &groundEntity)) {
        return -1;
    }
    return groundEntity.IsValid() ? 1 : 0;
}

// Crouched for the gun's recovery: the pawn's FL_DUCKING, the tick's own, as the game times recovery by it (of the
// ticks it changed on, 4,358 decayed at the rate it gives and 3 at the tick before's, docs/validation.md finding 39).
constexpr uint32_t kFlDucking = 1u << 1;
static int ReadIsCrouched(const uint8_t* pawn) {
    uint32_t flags = 0;
    if (!ReadField(pawn, FIELD_HUD_FLAGS, &flags)) {
        return -1;
    }
    return (flags & kFlDucking) != 0 ? 1 : 0;
}

static void ReadWeaponAt(uint8_t* entitySystem, CEntityHandle weaponHandle, PawnReading* reading);

static void ReadWeapon(uint8_t* entitySystem, PawnReading* reading) {
    CEntityHandle weaponHandle;
    if (!ReadActiveWeaponHandle(reading->pawn, &weaponHandle)) {
        return;
    }
    if (reading->pawnIndex != 0 && reading->pawnIndex == networkWeaponPawnIndex) {
        weaponHandle = networkWeaponHandle;
    }
    ReadWeaponAt(entitySystem, weaponHandle, reading);
}

// One weapon entity's definition, mode and accuracy penalty, into reading.
static void ReadWeaponAt(uint8_t* entitySystem, CEntityHandle weaponHandle, PawnReading* reading) {
    reading->weaponDefinitionIndex = -1;
    reading->weapon = NULL;
    reading->designerName = NULL;
    reading->weaponMode = -1;
    reading->hasAccuracyPenalty = false;
    reading->hasRecoilIndex = false;
    CEntityIdentity* weaponIdentity = GetEntityIdentity(entitySystem, weaponHandle.GetEntryIndex());
    if (weaponIdentity == NULL) {
        return;
    }
    const uint8_t* weapon = (const uint8_t*)weaponIdentity->m_pInstance;

    int attributeManager = GetSchemaOffset(FIELD_HUD_ATTRIBUTE_MANAGER);
    int item = GetSchemaOffset(FIELD_HUD_ATTRIBUTE_ITEM);
    int definitionIndex = GetSchemaOffset(FIELD_HUD_ITEM_DEFINITION_INDEX);
    uint16_t itemDefinitionIndex = 0;
    if (attributeManager != -1 && item != -1 && definitionIndex != -1 &&
        ReadAt(weapon, attributeManager + item + definitionIndex, &itemDefinitionIndex)) {
        reading->weaponDefinitionIndex = itemDefinitionIndex;
        reading->weapon = FindHudWeapon(itemDefinitionIndex);
    }

    reading->designerName = ReadDesignerName(weaponIdentity);
    if (reading->weapon == NULL) {
        reading->weapon = FindHudWeaponByClassName(reading->designerName);
    }

    int32_t weaponMode = 0;
    if (ReadField(weapon, FIELD_HUD_WEAPON_MODE, &weaponMode) && (weaponMode == 0 || weaponMode == 1)) {
        reading->weaponMode = weaponMode;
    }
    reading->hasAccuracyPenalty = ReadField(weapon, FIELD_HUD_ACCURACY_PENALTY, &reading->accuracyPenalty);
    reading->hasRecoilIndex = ReadField(weapon, FIELD_HUD_RECOIL_INDEX, &reading->recoilIndex);
}

static bool ReadPawn(uint8_t* entitySystem, const CEntityIdentity* controller, PawnReading* reading) {
    CEntityIdentity* pawnIdentity = FindPawn(entitySystem, controller);
    if (pawnIdentity == NULL) {
        return false;
    }
    reading->pawn = (const uint8_t*)pawnIdentity->m_pInstance;
    reading->pawnIndex = pawnIdentity->GetEntityIndex().Get();

    uint8_t lifeState = 0;
    bool controllerAlive = true;
    if (ReadField(reading->pawn, FIELD_HUD_LIFE_STATE, &lifeState)) {
        reading->isAlive = lifeState == 0;
    } else {
        reading->isAlive =
            !ReadField(controller->m_pInstance, FIELD_PAWN_IS_ALIVE, &controllerAlive) || controllerAlive;
    }

    const uint8_t* sceneNode = NULL;
    if (!ReadField(reading->pawn, FIELD_GAME_SCENE_NODE, &sceneNode) || !IsPlausiblePointer(sceneNode) ||
        !ReadField(sceneNode, FIELD_SCENE_NODE_ABS_ORIGIN, &reading->position)) {
        return false;
    }

    // m_vecAbsOrigin is where the pawn is drawn: interpolated, and for the spectated player re-simulated by TrueView,
    // which wobbles it by a few units and made position deltas spike past 400 u/s (T2, Mirage). The network origin is
    // what the server sent. Its CNetworkOriginCellCoordQuantizedVector starts with the decoded position (cells at
    // +0x10, quantized parts from +0x18; logged in-game, build 14194), the same pattern as the velocity vector. Used
    // when it sits within kMaxOriginDisagreement of the rendered origin, as a check that the layout still holds.
    float networkOrigin[3];
    int networkOriginOffset = GetSchemaOffset(FIELD_HUD_NETWORK_ORIGIN);
    if (networkOriginOffset != -1 && ReadAt(sceneNode, networkOriginOffset, &networkOrigin) &&
        IsCloseOrigin(networkOrigin, reading->position)) {
        memcpy(reading->position, networkOrigin, sizeof(networkOrigin));
        reading->isNetworkPosition = true;
    }

    reading->hasSimulationTime = ReadField(reading->pawn, FIELD_HUD_SIMULATION_TIME, &reading->simulationTime);
    uint8_t interpolationFrame = 0;
    reading->interpolationFrame =
        ReadField(reading->pawn, FIELD_HUD_INTERPOLATION_FRAME, &interpolationFrame) ? interpolationFrame : -1;
    reading->hasServerVelocity = ReadNetworkVelocity(reading->pawn, FIELD_HUD_SERVER_VELOCITY, reading->serverVelocity);
    reading->hasClientVelocity = ReadNetworkVelocity(reading->pawn, FIELD_HUD_CLIENT_VELOCITY, reading->clientVelocity);
    reading->hasAbsVelocity = ReadField(reading->pawn, FIELD_HUD_ABS_VELOCITY, &reading->absVelocity);

    bool isScoped = false;
    reading->isScoped = ReadField(reading->pawn, FIELD_HUD_IS_SCOPED, &isScoped) ? (isScoped ? 1 : 0) : -1;
    reading->hasVelocityModifier = ReadField(reading->pawn, FIELD_HUD_VELOCITY_MODIFIER, &reading->velocityModifier);
    reading->isOnGround = ReadIsOnGround(reading->pawn);
    if (reading->pawnIndex != 0 && reading->pawnIndex == networkGroundPawnIndex) {
        reading->isOnGround = networkIsOnGround ? 1 : 0;
    }
    // As the demo sent it, like the ground state: TrueView re-simulates the spectated pawn's crouch too.
    reading->isCrouched = ReadIsCrouched(reading->pawn);
    if (reading->pawnIndex != 0 && reading->pawnIndex == networkCrouchPawnIndex) {
        reading->isCrouched = networkIsCrouched ? 1 : 0;
    }
    if (reading->pawnIndex != 0 && reading->pawnIndex == networkModifierPawnIndex) {
        reading->hasVelocityModifier = true;
        reading->velocityModifier = networkModifier;
        reading->velocityModifierTick = networkModifierTick;
    }

    ReadWeapon(entitySystem, reading);
    return true;
}

struct WeaponLimit {
    int modeIndex = 0;
    float maxSpeed = 0.f;
    float threshold = 0.f;
    bool showsThreshold = false;  // a gun with a known max speed
};

static WeaponLimit LimitOf(const PawnReading& reading) {
    WeaponLimit limit;
    if (reading.weapon == NULL) {
        return limit;
    }
    HudWeaponModeInput modeInput;
    modeInput.hasWeaponMode = reading.weaponMode != -1;
    modeInput.weaponMode = reading.weaponMode;
    modeInput.hasIsScoped = reading.isScoped != -1;
    modeInput.isScoped = reading.isScoped == 1;
    limit.modeIndex = SelectHudWeaponModeIndex(*reading.weapon, modeInput);
    limit.maxSpeed = GetHudWeaponMaxSpeed(*reading.weapon, limit.modeIndex);
    limit.threshold = GetHudAccuracyThreshold(limit.maxSpeed);
    limit.showsThreshold = HudWeaponShowsThreshold(reading.weapon->category);
    return limit;
}

static void ApplyWeapon(const PawnReading& reading) {
    snapshot.weaponDefinitionIndex = reading.weaponDefinitionIndex;
    snapshot.weaponItemDef = reading.weapon != NULL ? reading.weapon->itemDefinitionIndex : 0;
    snapshot.weaponMode = reading.weaponMode;
    snapshot.hasAccuracyPenalty = reading.hasAccuracyPenalty;
    snapshot.accuracyPenalty = reading.accuracyPenalty;
    snapshot.isWeaponKnown = reading.weapon != NULL;
    snapshot.weaponClassName = reading.weapon != NULL ? reading.weapon->className : reading.designerName;
    snapshot.weaponCategory = reading.weapon != NULL ? reading.weapon->category : HudWeaponCategory::Other;
    snapshot.modeIndex = 0;
    snapshot.maxSpeed = 0.f;
    snapshot.threshold = 0.f;
    snapshot.showsThreshold = false;
    snapshot.hasScopedSpeed =
        reading.weapon != NULL && reading.weapon->maxSpeedScoped != reading.weapon->maxSpeedUnscoped;
    WeaponLimit limit = LimitOf(reading);
    snapshot.modeIndex = limit.modeIndex;
    snapshot.maxSpeed = limit.maxSpeed;
    snapshot.threshold = limit.threshold;
    snapshot.showsThreshold = limit.showsThreshold;
}

// The game rules entity (cs_gamerules), found by its designer name and looked for again when the cached index stops
// matching. A search walks every entity slot, so it runs at most once every kGameRulesSearchFrames frames.
constexpr int kGameRulesSearchFrames = 64;
constexpr int kGameRulesMaxIndex = 8192;
static int gameRulesIndex = -1;
static int framesSinceGameRulesSearch = kGameRulesSearchFrames;
static bool hasLoggedRound = false;

static bool IsGameRulesProxy(const CEntityIdentity* identity) {
    const char* name = ReadDesignerName(identity);
    return name != NULL && strcmp(name, "cs_gamerules") == 0;
}

// The round counter for the first-shot tally: m_nRoundStartCount goes up when a round starts, so a round's shots
// after its end (the few seconds before the next) stay in it. m_totalRoundsPlayed, which goes up when a round ends, is
// the fallback.
static void ReadRound(uint8_t* entitySystem) {
    currentRound = -1;
    isWarmup = false;
    isFreezePeriod = false;
    CEntityIdentity* proxy = gameRulesIndex >= 0 ? GetEntityIdentity(entitySystem, gameRulesIndex) : NULL;
    if (proxy == NULL || !IsGameRulesProxy(proxy)) {
        proxy = NULL;
        gameRulesIndex = -1;
        if (++framesSinceGameRulesSearch < kGameRulesSearchFrames) {
            return;
        }
        framesSinceGameRulesSearch = 0;
        for (int index = 0; index < kGameRulesMaxIndex && proxy == NULL; index++) {
            CEntityIdentity* identity = GetEntityIdentity(entitySystem, index);
            if (identity != NULL && IsGameRulesProxy(identity)) {
                proxy = identity;
                gameRulesIndex = index;
            }
        }
        if (proxy == NULL) {
            return;
        }
    }

    const void* rules = NULL;
    if (!ReadField(proxy->m_pInstance, FIELD_HUD_GAME_RULES, &rules) || !IsPlausiblePointer(rules)) {
        return;
    }
    bool isStartCount = GetSchemaOffset(FIELD_HUD_ROUND_START_COUNT) != -1;
    uint8_t startCount = 0;
    int32_t roundsPlayed = 0;
    if (isStartCount ? ReadField(rules, FIELD_HUD_ROUND_START_COUNT, &startCount)
                     : ReadField(rules, FIELD_HUD_TOTAL_ROUNDS_PLAYED, &roundsPlayed) && roundsPlayed >= 0) {
        currentRound = isStartCount ? startCount : roundsPlayed;
    }
    bool warmup = false;
    isWarmup = ReadField(rules, FIELD_HUD_WARMUP_PERIOD, &warmup) && warmup;
    bool freeze = false;
    isFreezePeriod = ReadField(rules, FIELD_HUD_FREEZE_PERIOD, &freeze) && freeze;
    if (!hasLoggedRound && currentRound != -1) {
        hasLoggedRound = true;
        Log("HUD: round counter %s = %d (game rules at entity %d)",
            isStartCount ? "m_nRoundStartCount" : "m_totalRoundsPlayed", currentRound, gameRulesIndex);
    }
}

// The server tick of the snapshot on screen: the latest simulation time among the players TrueView doesn't
// re-simulate. The spectated player's own runs up to 3 ticks ahead when TrueView predicts it (M4), so it's only the
// fallback, for when nobody else is alive. In the same numbering as CMsgServerUserCmd.server_tick_executed.
static bool ReadShownTick(uint8_t* entitySystem, uint64_t spectatedSteamIdNow, const PawnReading& spectated,
                          int* tick) {
    bool found = false;
    float latest = 0.f;
    PlayerController controllers[maxPlayerSlots];
    int count = ListPlayerControllers(controllers, maxPlayerSlots);
    for (int i = 0; i < count; i++) {
        const PlayerController& controller = controllers[i];
        if (controller.isHltv || !controller.isAlive || controller.steamId == spectatedSteamIdNow) {
            continue;
        }

        CEntityIdentity* identity = FindPlayerController(controller.entityIndex, controller.steamId);
        CEntityIdentity* pawn = identity != NULL ? FindPawn(entitySystem, identity) : NULL;
        float simulationTime = 0.f;
        if (pawn == NULL || !ReadField(pawn->m_pInstance, FIELD_HUD_SIMULATION_TIME, &simulationTime) ||
            !std::isfinite(simulationTime) || simulationTime <= 0.f) {
            continue;
        }
        if (!found || simulationTime > latest) {
            latest = simulationTime;
            found = true;
        }
    }

    if (!found) {
        if (!spectated.hasSimulationTime || !std::isfinite(spectated.simulationTime) ||
            spectated.simulationTime <= 0.f) {
            return false;
        }
        latest = spectated.simulationTime;
    }

    *tick = (int)std::lround(latest / tickInterval);
    return true;
}

static bool UpdateSpectated(uint8_t* entitySystem, int tick) {
    SpectatedPlayer spectated;
    if (!GetSpectatedPlayer(&spectated)) {
        return false;
    }

    CEntityIdentity* controller = FindPlayerController(spectated.controllerEntityIndex, spectated.steamId);
    PawnReading reading;
    if (controller == NULL || !ReadPawn(entitySystem, controller, &reading)) {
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
    input.hasNetworkedVelocity = reading.hasServerVelocity && !IsDeltaForced();
    input.networkedX = reading.serverVelocity[0];
    input.networkedY = reading.serverVelocity[1];
    input.networkedZ = reading.serverVelocity[2];
    snapshot.velocity = velocityTracker.Update(input);
    LogRawVelocityOnce(reading.pawn, snapshot.velocity.deltaSpeed);

    ApplyWeapon(reading);

    // The keys of the tick on screen, not the latest decoded ones, which run ahead of it (hud_keys.h).
    int playerSlot = spectated.controllerEntityIndex - 1;
    if (!ReadShownTick(entitySystem, spectated.steamId, reading, &shownTick)) {
        shownTick = -1;
    }
    snapshot.keysTick = shownTick;
    // The ground state read at the newest network update runs ahead of the screen while TrueView does: jumps and
    // landings came 2 ticks early (50 ticks in 100 s on FURIA vs NaVi, 4 Nov 2026). The networked velocity doesn't, and
    // in the demos it is never vertical on the ground (2.2 million ticks) and vertical in the air but on the first
    // tick of a jump or a fall. So meanwhile, a vertical speed is in the air and none is on the ground: that first
    // tick reads on the ground, 2 in 100 s. Otherwise the ground state read is exact, also on the landing tick, where
    // the velocity still shows the fall.
    bool isStateAhead = spectatedRollbackTick != -1 && spectatedNewestTick - spectatedRollbackTick <= 128;
    if (isStateAhead && snapshot.isOnGround != -1 && reading.hasServerVelocity && isNetworkedVelocityTrusted &&
        !IsDeltaForced()) {
        snapshot.isOnGround = reading.serverVelocity[2] == 0.f ? 1 : 0;
    }
    snapshot.hasButtons = shownTick != -1 ? HudKeysAt(playerSlot, shownTick, &snapshot.buttons)
                                          : HudKeysLatest(playerSlot, &snapshot.buttons);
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
        PawnReading reading;
        if (identity == NULL || !ReadPawn(entitySystem, identity, &reading) || !reading.isAlive) {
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
        row.hasButtons =
            shownTick != -1 ? HudKeysAt(playerSlot, shownTick, &row.buttons) : HudKeysLatest(playerSlot, &row.buttons);
        HudCsvWriteProbeRow(row);
    }
}

// Test runs: HUD_DEV_EXEC="demo_gototick 20000;demo_timescale 2" runs once when a demo starts, since the developer
// console may be off. Only reads the environment of the game process, which the test bench sets.
static void RunDevCommands() {
    const char* commands = getenv("HUD_DEV_EXEC");
    if (commands == NULL || commands[0] == '\0') {
        return;
    }

    std::string all(commands);
    size_t start = 0;
    while (start <= all.size()) {
        size_t end = all.find(';', start);
        std::string command = all.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (!command.empty()) {
            Log("HUD: dev command %s", command.c_str());
            QueueEngineCommand(command);
        }
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
}

// The developer console may be off, so the panel is on unless csdm_settings.json says csdm_buttons_overlay false.
// Set through the convar so its value matches and the console command still toggles it.
static void ShowPanelUnlessHidden() {
    if (hasCheckedDefaultVisibility) {
        return;
    }
    hasCheckedDefaultVisibility = true;

    bool isHidden = false;
    std::ifstream file(gameDirectory + "/csgo/cfg/csdm_settings.json");
    if (file.good()) {
        try {
            nlohmann::json settings = nlohmann::json::parse(file);
            auto it = settings.find("csdm_buttons_overlay");
            isHidden = it != settings.end() && it->is_boolean() && !it->get<bool>();
        } catch (const std::exception&) {
            // An unreadable file is reported by LoadSettings; keep the default.
        }
    }

    if (isHidden || IsButtonsOverlayVisible()) {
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

// This frame's tick jumped (HandleSeek), for the camera follow (UpdateFollow).
static bool wasSeekThisFrame = false;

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
    spectatedNewestTick = -1;
    spectatedRollbackTick = -1;
    for (OtherPlayer& other : otherPlayers) {
        other.states.Clear();
    }
    for (HudRecoveryClock& clock : otherClocks) {
        clock.Clear();  // the shots before the seek aren't the ones before the next
    }
    pendingRecordOnly.clear();
    // The records of the stretch played before it aren't record-only shots of the one after.
    fireBullets.SetWatchedFrom(INT_MAX);
    firstShotTally.Break();
    steadyLead.Clear();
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
    return &retention->Live(recordTick, PlayerKey(snapshot.steamId, snapshot.controllerIndex), snapshot.pawnIndex,
                            retentionPass);
}

// Keeps a tick's sample as the graph now holds it.
static HudTickRecord* RetainSample(int sampleTick) {
    const HudHistorySample* sample = panelFrame.history.At(sampleTick);
    HudTickRecord* record = sample != NULL ? LiveRecord(sampleTick) : NULL;
    if (record != NULL) {
        record->hasSample = true;
        record->sample = *sample;
    }
    return record;
}

// Keeps a call made to the shot tracker on this frame, in the record of the frame's tick.
static void RetainCall(int recordTick, const HudTrackerCall& call) {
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
    request.player = PlayerKey(snapshot.steamId, snapshot.controllerIndex);
    request.steamId = snapshot.steamId;
    request.controllerIndex = snapshot.controllerIndex;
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
        const char* path = getenv("HUD_HISTORY_FILE");
        historyFilePath = path != NULL ? path : "";
        if (!historyFilePath.empty()) {
            Log("HUD: history file expected at %s", historyFilePath.c_str());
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
            // Not written yet is the usual case while the game starts.
            if (error != historyFileError && error != "can't be opened") {
                Log("HUD: history file not used: %s", error.c_str());
            }
            historyFileError = error;
            return;
        }
        Log("HUD: history file loaded: %s, %d players, ticks %d to %d, %s shots", historyFile.MapName().c_str(),
            historyFile.PlayerCount(), historyFile.FirstTick(), historyFile.LastTick(),
            (historyFile.Flags() & kHudHistoryShotsFromGameEvents) != 0 ? "game event" : "last shot time");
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
// --- Bad shots (hud_shot_index.h) --------------------------------------------------------------------------------

// Every player's bad shots in the whole demo, in the file's ticks: indexed on a thread of its own once the history file
// is there (0.3 s for a 60 MB file once it's cached, which it is right after hud-history.exe wrote it), from its own
// handle on the file, so the game thread's reads for the graph aren't touched. Logged by the game thread when done.
struct BadShotIndexJob {
    std::atomic<bool> isDone{false};
    std::atomic<bool> isCancelled{false};
    bool isOk = false;                           // the rest is written before isDone, read after
    std::vector<std::vector<int>> badFileTicks;  // by player row
    // The kills to step through (hud_kills.h), in file ticks, and what their line needs: the kill table and every
    // player's Steam ID, controller index (for a bot) and name. Empty for a file without a kill table.
    bool hasKills = false;
    std::vector<HudKillStop> killStops;
    std::vector<HudFileKill> kills;
    std::vector<uint64_t> playerSteamIds;
    std::vector<int> playerControllers;
    std::vector<std::string> playerNames;
    // The kill sheet (shared/kill_sheet.h), made here and written only when the menu asks for it. Empty without kills.
    std::string sheetBytes;
    double milliseconds = 0.0;
    std::string error;
};
static std::shared_ptr<BadShotIndexJob> badShotJob;
static bool hasLoggedBadShotJob = false;
// The followed player's bad shots in demo ticks, for the row and offset they were made with.
static std::vector<int> badShotTicks;
static int badShotTicksRow = -1;
static int badShotTicksOffset = 0;
// Requests from the mouse handlers (HudRequestBadShotStep, HudRequestShotReplay).
static std::atomic<int> requestedBadShotStep{0};
static std::atomic<int> requestedReplayTick{-1};
// The shot jumped to, while playback is around it: ◁ ▷ step from it, the counter shows it.
static int landedShotTick = -1;
// The landing under way: seek, play into the shot, pause after it (HudLandingTracker).
static HudLandingTracker landing;
static std::chrono::steady_clock::time_point landingStart;
// The camera follow (below): a jump to someone's shot makes them the player followed.
static void FollowJumpedPlayer();

// Kill steps (hud_kills.h): the stops ◁ ▷ go through now, as indexes into the job's killStops with their kill ticks in
// demo ticks; the player whose kills they are with hud_kills_of_player (-1 everyone's), and the offset they were made
// with.
static std::vector<int> killStopIndexes;
static std::vector<int> killTicks;
static int killTicksRow = -2;
static int killTicksOffset = 0;
static size_t killTicksCount = 0;
// The kill landed on, as an index into the job's killStops (-1 none), its landing in demo ticks, and whose eyes the
// camera is in. The kill line shows while playback is around it (HudKeepsLandedKill).
static int landedKill = -1;
static HudLanding landedKillLanding;
static bool isVictimView = false;
// From the kill line's views: 0 the killer's, 1 the victim's, -1 none.
static std::atomic<int> requestedKillView{-1};

void HudRequestBadShotStep(int direction) { requestedBadShotStep = direction > 0 ? 1 : -1; }

void HudRequestShotReplay(int demoTick) { requestedReplayTick = demoTick; }

void HudRequestKillView(bool isVictim) { requestedKillView = isVictim ? 1 : 0; }

// The kill sheet the menu writes: where the launcher said it goes (HUD_KILL_SHEET, next to the demo; LOCALAPPDATA for
// the fallback), and the write under way, on a thread of its own so a slow disk never holds up a frame.
struct KillSheetJob {
    std::atomic<bool> isDone{false};
    KillSheetWrite write;  // written before isDone, read after
};
static std::shared_ptr<KillSheetJob> killSheetJob;
static bool hasReadKillSheetPath = false;
static std::wstring killSheetPath;
static std::wstring killSheetFallback;
static std::atomic<bool> requestedKillSheet{false};
// How the last press went; Ready before the first.
static HudKillSheetState killSheetState = HudKillSheetState::Ready;

void HudRequestKillSheet() { requestedKillSheet = true; }

// The menu's row for this frame, and a press since the last. isIndexed: the index job is done and went well.
static void UpdateKillSheet(bool isIndexed) {
    if (!hasReadKillSheetPath) {
        hasReadKillSheetPath = true;
        const wchar_t* path = _wgetenv(L"HUD_KILL_SHEET");
        const wchar_t* localAppData = _wgetenv(L"LOCALAPPDATA");
        killSheetPath = path != nullptr ? path : L"";
        killSheetFallback = localAppData != nullptr && localAppData[0] != L'\0' ? KillSheetFallbackFolder(localAppData)
                                                                                : std::wstring();
        if (killSheetPath.empty()) {
            Log("HUD: no kill sheet path from the launcher: the menu can't write one");
        }
    }
    const BadShotIndexJob* job = badShotJob.get();
    bool canWrite = !killSheetPath.empty() && isIndexed && job->hasKills && !job->sheetBytes.empty();

    if (killSheetJob != nullptr && killSheetJob->isDone) {
        const KillSheetWrite& write = killSheetJob->write;
        std::string where = KillSheetUtf8(write.path);
        size_t kills = job != nullptr ? job->killStops.size() : 0;
        switch (write.result) {
            case KillSheetResult::Written:
                killSheetState = HudKillSheetState::Written;
                Log("HUD: kill sheet written: %s (%zu kills)", where.c_str(), kills);
                break;
            case KillSheetResult::WrittenToFallback:
                killSheetState = HudKillSheetState::WrittenToAppData;
                Log("HUD: kill sheet written: %s (%zu kills; the demo's folder can't be written)", where.c_str(),
                    kills);
                break;
            case KillSheetResult::AlreadyThere:
                killSheetState = HudKillSheetState::AlreadyThere;
                Log("HUD: kill sheet already there, kept as it is: %s", where.c_str());
                break;
            default:
                killSheetState = HudKillSheetState::Failed;
                Log("HUD: kill sheet not written: %s", write.error.c_str());
                break;
        }
        killSheetJob = nullptr;
    }

    if (requestedKillSheet.exchange(false)) {
        if (!canWrite) {
            Log("HUD: no kill sheet to write (%s)", killSheetPath.empty() ? "no path from the launcher"
                                                    : !isIndexed          ? "the demo isn't indexed yet"
                                                                          : "the history file has no kills");
        } else if (killSheetJob == nullptr) {
            auto write = std::make_shared<KillSheetJob>();
            killSheetJob = write;
            std::shared_ptr<BadShotIndexJob> index = badShotJob;
            std::wstring path = killSheetPath;
            std::wstring fallback = killSheetFallback;
            std::thread([write, index, path, fallback]() {
                try {
                    write->write = WriteKillSheetFile(path, fallback, index->sheetBytes);
                } catch (const std::exception& exception) {
                    write->write.result = KillSheetResult::Failed;
                    write->write.error = exception.what();
                }
                write->isDone = true;
            }).detach();
            Log("HUD: writing the kill sheet: %s", KillSheetUtf8(path).c_str());
        }
    }

    panelFrame.killSheet = !canWrite                 ? HudKillSheetState::Unavailable
                           : killSheetJob != nullptr ? HudKillSheetState::Writing
                                                     : killSheetState;
}

static void StartBadShotIndex(const std::string& path) {
    auto job = std::make_shared<BadShotIndexJob>();
    badShotJob = job;
    hasLoggedBadShotJob = false;
    std::thread([job, path]() {
        auto start = std::chrono::steady_clock::now();
        try {
            HudHistoryFile file;
            std::string error;
            if (!file.Open(path.c_str(), &error)) {
                job->error = error;
            } else {
                job->badFileTicks.resize((size_t)file.PlayerCount());
                bool isOk = true;
                // Every player's, kept for the kill sheet's verdicts.
                std::vector<std::vector<HudIndexedBurst>> allBursts((size_t)file.PlayerCount());
                for (int player = 0; player < file.PlayerCount() && !job->isCancelled; player++) {
                    std::vector<HudIndexedBurst>& bursts = allBursts[(size_t)player];
                    if (!HudIndexBursts(file, player, &bursts)) {
                        job->error = "can't be read";
                        isOk = false;
                        break;
                    }
                    for (const HudIndexedBurst& burst : bursts) {
                        // Warmup and the time before the first round aren't the match (as the shot report counts).
                        if (HudIsBadShot(burst.verdict) && burst.isInMatch) {
                            job->badFileTicks[(size_t)player].push_back(burst.fileTick);
                        }
                    }
                }
                // The kills: where each fight started, from the killers' shots.
                std::vector<std::vector<int>> shotTicks;
                if (isOk && file.HasKillTable() && HudPlayerShotTicks(file, &shotTicks)) {
                    job->killStops = HudKillStops(file, shotTicks);
                    job->kills = file.Kills();
                    for (int player = 0; player < file.PlayerCount(); player++) {
                        job->playerSteamIds.push_back(file.PlayerSteamId(player));
                        job->playerControllers.push_back(file.PlayerControllerIndex(player));
                        job->playerNames.push_back(file.PlayerName(player));
                    }
                    job->hasKills = true;
                    job->sheetBytes = XlsxWorkbook(KillSheetFor(file, HudReviewKills(file, job->killStops, allBursts)));
                }
                job->isOk = isOk && !job->isCancelled;
            }
        } catch (const std::exception& exception) {
            job->error = exception.what();
            job->isOk = false;
        }
        job->milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        job->isDone = true;
    }).detach();
}

// Plays into the shot at this demo tick from 1.5 s before, at 1x at most (at 2x or 4x the panel can't judge it), and
// pauses 0.5 s after it (UpdateLanding), with the camera on the player on screen. tick: the tick on screen.
static void LandOnShot(int shotTick, int tick) {
    landing.Start(shotTick, tick);
    const HudLanding& target = landing.Landing();
    QueueSeek(target.seekTick, snapshot.isValid ? snapshot.steamId : 0);
    bool isFast = snapshot.timeScale > 1.f;
    if (isFast) {
        QueueEngineCommand("demo_timescale 1");
    }
    QueueEngineCommand("demo_resume");
    landedShotTick = shotTick;
    landedKill = -1;  // a click on a shot leaves the kill landed on
    isVictimView = false;
    landingStart = std::chrono::steady_clock::now();
    Log("HUD: landing on the shot at tick %d: playing from tick %d%s, pausing at tick %d", shotTick, target.seekTick,
        isFast ? " at 1x" : "", target.pauseTick);
    FollowJumpedPlayer();
}

// The landing's pause, once playback has come through the lead-in to the pause tick. Dropped when playback goes
// elsewhere (a seek of the user's) or the seek never lands.
static void UpdateLanding(int tick) {
    double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - landingStart).count();
    int landingPauseTick = landing.Landing().pauseTick;
    switch (landing.Update(tick, wasSeekThisFrame, snapshot.isSkipping, snapshot.isPaused, seconds)) {
        case HudLandingStep::Pause:
            QueueEngineCommand("demo_pause");
            Log("HUD: landed: paused at tick %d, %d ticks after the shot at tick %d", tick, tick - landing.ShotTick(),
                landing.ShotTick());
            break;
        case HudLandingStep::Dropped:
            Log("HUD: landing dropped at tick %d: playback went elsewhere", tick);
            break;
        case HudLandingStep::TimedOut:
            Log("HUD: landing dropped: playback didn't reach tick %d", landingPauseTick);
            break;
        default:
            break;
    }
}

// The camera follow (below): a jump to a kill follows the killer, or the victim in their eyes.
static void FollowKillPlayer(uint64_t player);

// Plays the kill's fight from its landing (hud_kills.h), at 1x at most, with the camera on the killer or the victim,
// and pauses after the kill (UpdateLanding). offset: file tick = demo tick + offset.
static void LandOnKill(int stopIndex, bool isVictim, int tick, int offset) {
    const BadShotIndexJob& job = *badShotJob;
    const HudKillStop& stop = job.killStops[(size_t)stopIndex];
    HudLanding target;
    target.seekTick = stop.landing.seekTick - offset > 0 ? stop.landing.seekTick - offset : 0;
    target.pauseTick = stop.landing.pauseTick - offset;
    int killTick = stop.killTick - offset;
    landing.Start(target, killTick, tick);
    int player = isVictim ? stop.victim : stop.killer;
    bool isKnown = player >= 0 && player < (int)job.playerSteamIds.size();
    uint64_t steamId = isKnown ? job.playerSteamIds[(size_t)player] : 0;
    int controller = isKnown ? job.playerControllers[(size_t)player] : 0;
    // The seek puts the camera on them once it lands (a bot, without a Steam ID, through the follow only).
    QueueSeek(target.seekTick, steamId);
    bool isFast = snapshot.timeScale > 1.f;
    if (isFast) {
        QueueEngineCommand("demo_timescale 1");
    }
    QueueEngineCommand("demo_resume");
    landedShotTick = -1;
    landedKill = stopIndex;
    landedKillLanding = target;
    isVictimView = isVictim;
    landingStart = std::chrono::steady_clock::now();
    auto name = [&](int row) {
        return row >= 0 && row < (int)job.playerNames.size() ? job.playerNames[(size_t)row].c_str() : "?";
    };
    Log("HUD: landing on kill %d at tick %d (%s > %s): playing from tick %d%s in the %s's eyes, pausing at tick %d",
        stop.number, killTick, name(stop.killer), name(stop.victim), target.seekTick, isFast ? " at 1x" : "",
        isVictim ? "victim" : "killer", target.pauseTick);
    if (isKnown) {
        FollowKillPlayer(PlayerKey(steamId, controller));
    }
}

// The kill steps' counter, the ◁ ▷ requests and the kill line, for this frame. isReady: the file is indexed and lined
// up with the demo (offset: file tick = demo tick + offset).
static void UpdateKillSteps(int tick, bool isReady, int offset) {
    const BadShotIndexJob* job = badShotJob.get();
    bool hasKills = isReady && job != nullptr && job->hasKills;
    if (landedKill >= 0 && (!hasKills || !HudKeepsLandedKill(landedKillLanding, tick, landing.IsActive()) ||
                            landedKill >= (int)job->killStops.size())) {
        landedKill = -1;
        isVictimView = false;
    }

    if (hasKills) {
        // hud_kills_of_player: the player on screen's kills; while on one of them, still theirs in the victim's eyes.
        int row = -1;
        if (HudAreKillsOfPlayerOnly()) {
            row = landedKill >= 0 ? job->killStops[(size_t)landedKill].killer
                                  : historyFile.FindPlayer(snapshot.steamId, snapshot.controllerIndex);
        }
        if (row != killTicksRow || offset != killTicksOffset || killTicksCount != job->killStops.size()) {
            killStopIndexes.clear();
            killTicks.clear();
            for (size_t i = 0; i < job->killStops.size(); i++) {
                const HudKillStop& stop = job->killStops[i];
                if (row < 0 || stop.killer == row) {
                    killStopIndexes.push_back((int)i);
                    killTicks.push_back(stop.killTick - offset);
                }
            }
            killTicksRow = row;
            killTicksOffset = offset;
            killTicksCount = job->killStops.size();
        }
    }
    int landedPosition = -1;
    for (size_t i = 0; i < killStopIndexes.size() && landedKill >= 0; i++) {
        if (killStopIndexes[i] == landedKill) {
            landedPosition = (int)i;
        }
    }
    if (hasKills) {
        panelFrame.badShotState = HudBadShotState::Ready;
        panelFrame.badShotCount = (int)killTicks.size();
        panelFrame.badShotPosition = HudKillPosition(killTicks, tick, landedPosition);
        panelFrame.hasPreviousBadShot = HudPreviousKill(killTicks, tick, landedPosition) >= 0;
        panelFrame.hasNextBadShot = HudNextKill(killTicks, tick, landedPosition) >= 0;
    }

    int step = requestedBadShotStep.exchange(0);
    if (step != 0) {
        int target = !hasKills  ? -1
                     : step > 0 ? HudNextKill(killTicks, tick, landedPosition)
                                : HudPreviousKill(killTicks, tick, landedPosition);
        if (target >= 0) {
            LandOnKill(killStopIndexes[(size_t)target], false, tick, offset);
        } else {
            Log("HUD: no %s kill to go to (%s)", step > 0 ? "next" : "previous",
                hasKills  ? "none that way"
                : isReady ? "the history file has no kills"
                          : "not indexed or lined up yet");
        }
    }
    int view = requestedKillView.exchange(-1);
    if (view >= 0) {
        if (hasKills && landedKill >= 0) {
            LandOnKill(landedKill, view == 1, tick, offset);
        } else {
            Log("HUD: %s view pressed with no kill landed on", view == 1 ? "victim" : "killer");
        }
    }

    if (hasKills && landedKill >= 0) {
        const HudKillStop& stop = job->killStops[(size_t)landedKill];
        const HudFileKill& kill = job->kills[(size_t)stop.index];
        char clock[16];
        HudFormatRoundClock(kill, clock, sizeof(clock));
        snprintf(panelFrame.killLineLeft, sizeof(panelFrame.killLineLeft), "R%d%s%s", kill.round,
                 clock[0] != '\0' ? " " : "", clock);
        auto name = [&](int row) {
            return row >= 0 && row < (int)job->playerNames.size() ? job->playerNames[(size_t)row].c_str() : "?";
        };
        snprintf(panelFrame.killKiller, sizeof(panelFrame.killKiller), "%s", name(stop.killer));
        snprintf(panelFrame.killVictim, sizeof(panelFrame.killVictim), "%s", name(stop.victim));
        std::string notes = HudKillNotes(kill);
        snprintf(panelFrame.killLineRight, sizeof(panelFrame.killLineRight), "%s%s%s", HudKillWeaponName(kill).c_str(),
                 notes.empty() ? "" : " \xC2\xB7 ", notes.c_str());
        panelFrame.hasKillLine = true;
        panelFrame.isVictimView = isVictimView;
    }
}

// The counter and the ◁ ▷ buttons' state for this frame, and what the mouse asked for since the last.
static void UpdateBadShots(int tick) {
    bool isKills = HudGetStepMode() == HudStepMode::Kills;
    panelFrame.isKillSteps = isKills;
    panelFrame.hasKillLine = false;
    panelFrame.isVictimView = false;
    panelFrame.badShotState = historyFilePath.empty() ? HudBadShotState::NoFile : HudBadShotState::NotReady;
    panelFrame.badShotCount = 0;
    panelFrame.badShotPosition = 0;
    panelFrame.hasPreviousBadShot = false;
    panelFrame.hasNextBadShot = false;

    if (historyFile.IsOpen() && badShotJob == nullptr) {
        StartBadShotIndex(historyFilePath);
    }
    bool isIndexed = badShotJob != nullptr && badShotJob->isDone && badShotJob->isOk;
    if (badShotJob != nullptr && badShotJob->isDone && !hasLoggedBadShotJob) {
        hasLoggedBadShotJob = true;
        size_t total = 0;
        for (const std::vector<int>& ticks : badShotJob->badFileTicks) {
            total += ticks.size();
        }
        if (isIndexed) {
            Log("HUD: bad shots indexed in %.0f ms: %zu in the file's %zu players", badShotJob->milliseconds, total,
                badShotJob->badFileTicks.size());
            if (badShotJob->hasKills) {
                Log("HUD: kills indexed: %zu to step through", badShotJob->killStops.size());
            } else {
                Log("HUD: kills not indexed: the history file has no kill table");
            }
        } else {
            Log("HUD: bad shots not indexed: %s", badShotJob->error.c_str());
        }
    }

    UpdateKillSheet(isIndexed);

    // The shot landed on stays the counter's while playback is around it.
    if (!HudKeepsLandedShot(landedShotTick, tick, landing.IsActive())) {
        landedShotTick = -1;
    }

    int offset = 0;
    int lead = 0;
    bool isReady = isIndexed && snapshot.isValid && HistoryFileOffset(tick, &offset, &lead);
    if (isKills) {
        UpdateKillSteps(tick, isReady, offset);
    } else {
        // Stepping through bad shots again: a kill landed on isn't the counter's any more.
        landedKill = -1;
        isVictimView = false;
        requestedKillView = -1;
    }
    if (isReady && !isKills) {
        int row = historyFile.FindPlayer(snapshot.steamId, snapshot.controllerIndex);
        if (row != badShotTicksRow || offset != badShotTicksOffset) {
            badShotTicks.clear();
            if (row >= 0 && row < (int)badShotJob->badFileTicks.size()) {
                for (int fileTick : badShotJob->badFileTicks[(size_t)row]) {
                    badShotTicks.push_back(fileTick - offset);  // file tick = demo tick + offset
                }
            }
            badShotTicksRow = row;
            badShotTicksOffset = offset;
        }
        panelFrame.badShotState = HudBadShotState::Ready;
        panelFrame.badShotCount = (int)badShotTicks.size();
        panelFrame.badShotPosition = HudBadShotPosition(badShotTicks, tick, landedShotTick);
        panelFrame.hasPreviousBadShot = HudPreviousBadShot(badShotTicks, tick, landedShotTick) >= 0;
        panelFrame.hasNextBadShot = HudNextBadShot(badShotTicks, tick, landedShotTick) >= 0;
    }

    int step = isKills ? 0 : requestedBadShotStep.exchange(0);
    if (step != 0) {
        int target = !isReady   ? -1
                     : step > 0 ? HudNextBadShot(badShotTicks, tick, landedShotTick)
                                : HudPreviousBadShot(badShotTicks, tick, landedShotTick);
        if (target >= 0) {
            LandOnShot(target, tick);
        } else {
            Log("HUD: no %s bad shot to go to (%s)", step > 0 ? "next" : "previous",
                isReady ? "none that way" : "not indexed or lined up yet");
        }
    }
    int replayTick = requestedReplayTick.exchange(-1);
    if (replayTick >= 0) {
        LandOnShot(replayTick, tick);
    }
    UpdateLanding(tick);
    // Paused where the jump landed: the shot row stays on that shot (HudLandedBurst).
    panelFrame.landedShotTick = landedShotTick >= 0 && !landing.IsActive() && snapshot.isPaused ? landedShotTick : -1;
}

// --- The camera on one player (hud_follow.h) ---------------------------------------------------------------------

static HudFollow follow;

static void FollowJumpedPlayer() {
    if (snapshot.isValid && follow.Choose(PlayerKey(snapshot.steamId, snapshot.controllerIndex))) {
        Log("HUD: follow: now player %llu: a jump to their shot", (unsigned long long)follow.Target());
    }
}

static void FollowKillPlayer(uint64_t player) {
    if (follow.Choose(player)) {
        Log("HUD: follow: now player %llu: a jump to their kill", (unsigned long long)follow.Target());
    }
}
static bool isFollowTargetSeen = false;
static bool hasLoggedFollowMissing = false;
static int followSpectates = 0;  // camera moves sent since it was last on the target
static std::chrono::steady_clock::time_point followStart;

// A demo starts: the player hud-launcher names (HUD_FOLLOW_PLAYER, a SteamID64: the Steam account signed in, or the
// one hud-launcher.ini sets), else nobody.
static void StartFollow() {
    const char* value = getenv("HUD_FOLLOW_PLAYER");
    uint64_t steamId = value != NULL ? strtoull(value, NULL, 10) : 0;
    follow.Start(steamId);
    isFollowTargetSeen = false;
    hasLoggedFollowMissing = false;
    followSpectates = 0;
    followStart = std::chrono::steady_clock::now();
    if (steamId != 0) {
        Log("HUD: follow: player %llu (HUD_FOLLOW_PLAYER)", (unsigned long long)steamId);
    }
}

static void UpdateFollow() {
    if (!follow.IsActive()) {
        return;
    }
    auto now = std::chrono::steady_clock::now();
    HudFollowInput input;
    SpectatedPlayer spectated;
    // A bot has no Steam ID: its key (PlayerKey) is still a player, not the free camera.
    input.spectated =
        GetSpectatedPlayer(&spectated) ? PlayerKey(spectated.steamId, spectated.controllerEntityIndex) : 0;
    int slot = -1;
    PlayerController controllers[maxPlayerSlots];
    int count = ListPlayerControllers(controllers, maxPlayerSlots);
    for (int i = 0; i < count; i++) {
        if (!controllers[i].isHltv &&
            PlayerKey(controllers[i].steamId, controllers[i].entityIndex) == follow.Target()) {
            input.isTargetPresent = true;
            input.isTargetAlive = controllers[i].isAlive;
            slot = controllers[i].entityIndex - 1;
        }
    }
    input.isSeek = wasSeekThisFrame;
    input.canAct = !snapshot.isSkipping;
    input.nowSeconds = std::chrono::duration<double>(now.time_since_epoch()).count();

    if (input.isTargetPresent && !isFollowTargetSeen) {
        isFollowTargetSeen = true;
        Log("HUD: follow: player %llu is in this demo (slot %d)", (unsigned long long)follow.Target(), slot);
    } else if (!isFollowTargetSeen && !hasLoggedFollowMissing) {
        // The history file lists everyone in the whole demo: its word counts. Without it, 30 s of not seeing them; a
        // demo recorded on the server can start before everyone has joined (review of 5 Nov 2026), so a file that
        // should come gets 90 s.
        double waited = std::chrono::duration<double>(now - followStart).count();
        bool isMissing = historyFile.IsOpen()
            ? historyFile.FindPlayer(follow.Target(), -1)<0 : waited>(historyFilePath.empty() ? 30.0 : 90.0);
        if (isMissing) {
            hasLoggedFollowMissing = true;
            Log("HUD: follow: player %llu isn't in this demo; the camera is left as it is",
                (unsigned long long)follow.Target());
        }
    }

    switch (follow.Update(input)) {
        case HudFollowEvent::Spectate:
            if (slot >= 0) {
                SpectatePlaybackPlayer(slot);
                followSpectates++;
                // Every attempt while it hasn't worked, but not a line every half second for long.
                if (followSpectates <= 3 || followSpectates % 20 == 0) {
                    Log("HUD: follow: camera to player %llu (slot %d, tick %d)", (unsigned long long)follow.Target(),
                        slot, snapshot.tick);
                }
            }
            break;
        case HudFollowEvent::SwitchedByHand:
            Log("HUD: follow: now player %llu: the camera was moved to them by hand (tick %d)",
                (unsigned long long)follow.Target(), snapshot.tick);
            break;
        case HudFollowEvent::Paused:
            Log("HUD: follow: paused, free camera (tick %d)", snapshot.tick);
            break;
        default:
            break;
    }
    if (input.spectated == follow.Target() && followSpectates > 0) {
        Log("HUD: follow: camera on player %llu (tick %d)", (unsigned long long)follow.Target(), snapshot.tick);
        followSpectates = 0;
    }
}

// Test runs only (HUD_DEV_GRAPH_DUMPS): a tick to write the graph on.
static bool IsGraphDumpTick(int tick) {
    if (!hasReadGraphDumps) {
        hasReadGraphDumps = true;
        const char* value = getenv("HUD_DEV_GRAPH_DUMPS");
        std::string all = value != NULL ? value : "";
        size_t start = 0;
        while (start < all.size()) {
            size_t end = all.find(',', start);
            std::string item = all.substr(start, end == std::string::npos ? std::string::npos : end - start);
            int first = 0;
            int count = 8;
            if (sscanf(item.c_str(), "%d:%d", &first, &count) >= 1 && count > 0) {
                graphDumpRanges.push_back({first, count});
            }
            if (end == std::string::npos) {
                break;
            }
            start = end + 1;
        }
        if (!graphDumpRanges.empty()) {
            Log("HUD: graph dumps asked for at %d ticks", (int)graphDumpRanges.size());
        }
    }
    for (const GraphDumpRange& range : graphDumpRanges) {
        if (tick >= range.first && tick < range.first + range.count) {
            return true;
        }
    }
    return false;
}

// The graph as published this frame, to hud-graph.csv: on a frame it was rebuilt on (RestoreGraph wrote the rebuilt
// part before), and on the ticks HUD_DEV_GRAPH_DUMPS asks for (the first frame of each).
static void DumpGraph(int tick) {
    if (!HudCsvIsEnabled()) {
        return;
    }
    bool isAsked = tick != lastGraphDumpTick && IsGraphDumpTick(tick);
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
    snapshot.timingTicks = shot.verdict == HudShotVerdict::Accurate     ? shot.ticksAccurateBefore
                           : shot.verdict == HudShotVerdict::Recovering ? shot.freshTicks
                                                                        : shot.ticksUntilAccurate;
    snapshot.isBurstStopFromHit = shot.hasShot && shot.isStopFromHit;
    HudFormatShotTiming(shot, panelFrame.tickInterval, snapshot.timingText, sizeof(snapshot.timingText));
    snapshot.previousSpeed = panelFrame.previousSpeed;
    snapshot.tickFraction = panelFrame.tickFraction;
    snapshot.drawnSpeed = HudDrawnSpeed(panelFrame.previousSpeed, panelFrame.speed, panelFrame.tickFraction);
    snapshot.liveState = HudLiveStateFor(panelFrame.hasPlayer, panelFrame.showsThreshold, panelFrame.isOnGround,
                                         snapshot.drawnSpeed, panelFrame.threshold);
    HudFormatLimitDistance(snapshot.liveState, snapshot.drawnSpeed, panelFrame.threshold, snapshot.distanceText,
                           sizeof(snapshot.distanceText));
    if (panelFrame.isLimitUnknown && snapshot.liveState == HudLiveState::Unknown) {
        snprintf(snapshot.distanceText, sizeof(snapshot.distanceText), "scope unknown");  // as the panel
    }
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
    // brought that tick's speed, and the reference has them there. The CSV log does the same (hud_csv.cpp). Taken on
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

    // The speed of the tick before, for the slow-motion blend: from the next tick only, else nothing to blend from.
    bool isNextTick = panelTick >= 0 && tick == panelTick + 1;
    if (tick != panelTick) {
        panelFrame.previousSpeed = isNextTick ? panelFrame.speed : snapshot.velocity.speed;
        panelTick = tick;
    }
    panelFrame.speed = snapshot.velocity.speed;
    panelFrame.isSpeedNetworked = snapshot.velocity.source == HudSpeedSource::Networked;
    panelFrame.showsThreshold = snapshot.isWeaponKnown && snapshot.showsThreshold;
    panelFrame.maxSpeed = snapshot.maxSpeed;
    panelFrame.threshold = snapshot.threshold;
    // The pawn's own scope flag: m_weaponMode also flips for the M4A1-S silencer and the R8's alternate fire.
    panelFrame.isScoped = snapshot.isScoped == 1;
    snprintf(panelFrame.weaponName, sizeof(panelFrame.weaponName), "%s",
             HudWeaponDisplayName(snapshot.weaponClassName));
    panelFrame.hasInputData = snapshot.hasButtons;
    panelFrame.buttons = snapshot.buttons;

    // What a CS2 update left unreadable (hud_fields.h): said in the header. A scoped gun whose scope can't be read has
    // no known limit: its state and shots are judged unknown, the way an unknown ground state is (G5), not by the
    // unscoped limit, which judged a scoped AWP shot at 50 u/s accurate before (finding 17).
    // "speed estimated" only when the demo's speed can't be read at all: the tracker also takes position changes for a
    // moment on a new pawn standing still, until it trusts the networked speed, and the header flickered with it
    // (review of 5 Nov 2026).
    HudFormatFieldsOff(fieldStatus, !fieldStatus.hasNetworkedSpeed || IsDeltaForced(), panelFrame.fieldsOff,
                       sizeof(panelFrame.fieldsOff));
    panelFrame.isLimitUnknown = panelFrame.showsThreshold && HudIsLimitUnknown(fieldStatus, snapshot.hasScopedSpeed);
    panelFrame.areShotsOff = !fieldStatus.hasShots;
    int judgedGround = panelFrame.isLimitUnknown ? -1 : snapshot.isOnGround;
    // An unknown ground state stays unknown: the word, the verdicts and the curve say so (measurement spec G5).
    panelFrame.isOnGround = judgedGround;
    // This tick's shots are judged by the limit of the tick drawn before (HudShotLimit), when it's recent enough.
    HudShotLimit tickLimit = {panelFrame.showsThreshold, snapshot.threshold, panelFrame.isLimitUnknown};
    // And put in bursts by that gun's recovery, at this tick's stance (hud_recovery.h).
    HudRecoveryInput tickRecovery;
    tickRecovery.itemDef = snapshot.weaponItemDef;
    tickRecovery.weaponMode = (int8_t)(snapshot.weaponMode == 1 ? 1 : 0);
    tickRecovery.isCrouched = (int8_t)snapshot.isCrouched;
    // The weapon held on the tick, for Rule F's events (a draw, a mode change): the demo's reading of the tick shown
    // (gameTicks), as the history file has it; the panel's weapon can show a switch a tick early (finding 8).
    int playerSlot = snapshot.controllerIndex - 1;
    const HudGameTick* shownState = playerSlot >= 0 && playerSlot < maxPlayerSlots && shownTick >= 0
                                        ? gameTicks[(size_t)playerSlot].At(shownTick)
                                        : nullptr;
    if (shownState != nullptr && shownState->modeIndex >= 0) {
        tickRecovery.heldItemDef = shownState->itemDef;
        tickRecovery.heldModeIndex = shownState->modeIndex;
    } else if (snapshot.weaponDefinitionIndex > 0) {
        const HudWeaponSpeed* held = FindHudWeapon(snapshot.weaponItemDef);
        tickRecovery.heldItemDef =
            snapshot.weaponItemDef != 0 ? snapshot.weaponItemDef : (uint16_t)snapshot.weaponDefinitionIndex;
        tickRecovery.heldModeIndex = (int8_t)HudGameModeIndex(held, snapshot.modeIndex);
    }
    if (tick != lastTickLimitTick) {
        bool isRecent =
            lastTickLimitTick >= 0 && tick > lastTickLimitTick && tick - lastTickLimitTick <= kHudMaxShotUpdateTicks;
        snapshot.shotLimit = isRecent ? lastTickLimit : tickLimit;
        snapshot.shotRecovery = isRecent && lastTickRecovery.itemDef != 0 ? lastTickRecovery : tickRecovery;
        snapshot.shotRecovery.isCrouched = tickRecovery.isCrouched;
        snapshot.shotRecovery.heldItemDef = tickRecovery.heldItemDef;
        snapshot.shotRecovery.heldModeIndex = tickRecovery.heldModeIndex;
        lastTickLimit = tickLimit;
        lastTickRecovery = tickRecovery;
        lastTickLimitTick = tick;
    }
    const HudWeaponSpeed* shotWeapon =
        snapshot.shotRecovery.itemDef != 0 ? FindHudWeapon(snapshot.shotRecovery.itemDef) : nullptr;
    int shotWindowTicks = HudRecoveryWindowTicks(shotWeapon, tickInterval);
    // A hit: the velocity modifier dropped since the tick before (hud_hits.h). The graph marks it, and an accurate
    // stretch that starts on it is the hit's, not the player's stop.
    snapshot.isHit = hitDetector.Update(tick, snapshot.pawnIndex, snapshot.isAlive, snapshot.hasVelocityModifier,
                                        snapshot.velocityModifier, snapshot.velocityModifierTick, tickInterval);
    float fraction = HudBarFraction(snapshot.velocity.speed, snapshot.maxSpeed);
    panelFrame.history.Push(tick, snapshot.velocity.speed, fraction, panelFrame.showsThreshold, snapshot.buttons,
                            snapshot.hasButtons, panelFrame.isOnGround,
                            HudSpeedAccuracyFor(snapshot.velocity.speed, snapshot.threshold), snapshot.isHit);
    // Kept for a later seek back or a switch back to this player (hud_history_store.h), with the shot tracker's calls.
    if (HudTickRecord* record = RetainSample(tick)) {
        // From the tick's first frame, as its sample (HudSpeedHistory::Store).
        if (record->shownTick < 0) {
            record->isNetworked = panelFrame.isSpeedNetworked;
            record->timeScale = snapshot.isSkipping ? 0.f : snapshot.timeScale;
            record->shownTick = shownTick;
            record->limit = tickLimit;
            record->gun = tickRecovery;
        }
    }
    if (frameSpectatedGap) {
        shotTracker.MarkGap();
        HudTrackerCall gap;
        gap.kind = HudTrackerCallKind::Gap;
        RetainCall(tick, gap);
    }
    shotTracker.SetTickInterval(tickInterval);
    // This tick's shots by the game's own record of them (hud_game_shot.h): their tick in the simulation time's
    // numbering (the record's and the readings'), from the last shot time; without one, the tick shown.
    int shotTick = shotSimulationTime >= 0.f ? (int)std::lround(shotSimulationTime / tickInterval) : shownTick;
    HudShotGame game;
    HudFactsSource factsSource = HudFactsSource::Live;
    bool hasGame = shots > 0 && snapshot.shotLimit.hasThreshold;
    if (hasGame) {
        game = JudgeShot(playerSlot, snapshot.pawnIndex, snapshot.shotRecovery.itemDef, shotTick, shotTime,
                         snapshot.steamId, snapshot.controllerIndex, &factsSource);
    }
    shotTracker.Update(tick, snapshot.velocity.speed, snapshot.threshold, panelFrame.showsThreshold, judgedGround,
                       shots, snapshot.shotLimit, snapshot.isHit, snapshot.shotRecovery, hasGame ? &game : nullptr);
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
    RetainCall(tick, update);
    panelFrame.shots = shotTracker;
    uint64_t player = PlayerKey(snapshot.steamId, snapshot.controllerIndex);
    snapshot.hasShotAdded = false;
    snapshot.shotCauseMs = -1;
    if (shots > 0 && snapshot.shotLimit.hasThreshold) {
        // As the shot row judged them: the game's record, RECOVERING included (HudShotTracker::LastAdded).
        const HudAddedShot& added = shotTracker.LastAdded();
        HudShotVerdict verdict = added.verdict;
        snapshot.hasShotAdded = true;
        snapshot.shotAdded = added;
        snapshot.shotCauseMs = added.freshTicks >= 0 ? (int)std::lround(added.freshTicks * tickInterval * 1000.f) : -1;
        rowShotsJudged++;
        rowShotsJoined += game.hasRecord ? 1 : 0;
        rowShotsByRecord += added.isFromRecord ? 1 : 0;
        recoveringShots += verdict == HudShotVerdict::Recovering ? 1 : 0;
        int tallyTick = TallyTick(shotSimulationTime >= 0.f ? shotTick : -1, tick);
        HudTallyRecord record = firstShotTally.Record(player, tallyTick, currentRound, verdict, true,
                                                      shotTracker.LastShotStart(), shotWindowTicks);
        HudShotRow row;
        row.tick = tallyTick;
        row.steamId = snapshot.steamId;
        row.round = currentRound;
        row.shots = shots;
        row.speed = snapshot.velocity.speed;
        row.threshold = snapshot.shotLimit.threshold;
        row.isOnGround = snapshot.isOnGround;
        row.verdict = HudShotVerdictName(verdict);
        row.source = "watched";
        row.verdictSource = VerdictSource(added.isFromRecord);
        row.cause = HudFreshCauseName(added.freshCause);
        row.facts = HudFactsSourceName(factsSource);
        row.lastShotTime = frameShotTime;
        row.simulationTime = frameShotSimulationTime;
        row.record = record == HudTallyRecord::Added      ? "added"
                     : record == HudTallyRecord::Replaced ? "replaced"
                                                          : "duplicate";
        HudCsvWriteShotRow(row);
    }
    // The log's list of this frame's shots, each on its own tick.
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
            int unreadTick = (int)std::lround(unread.simulationTime / tickInterval);
            uint16_t unreadGun = unread.itemDef != 0 ? unread.itemDef : snapshot.shotRecovery.itemDef;
            int unreadMode = unread.itemDef != 0 ? unread.weaponMode : snapshot.shotRecovery.weaponMode;
            HudFactsSource unreadFacts = unread.factsSource;
            HudShotGame unreadGame =
                unread.hasGame ? unread.game
                               : JudgeShot(playerSlot, snapshot.pawnIndex, unreadGun, unreadTick, unread.lastShotTime,
                                           snapshot.steamId, snapshot.controllerIndex, &unreadFacts);
            shotTracker.AddShot(unread.tick, unread.speed, unread.threshold, unread.verdict, unread.shots,
                                unread.isTickRead, unreadGun, unreadMode, &unreadGame);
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
            RetainCall(tick, added);
            const HudAddedShot& judged = shotTracker.LastAdded();
            rowShotsJudged++;
            rowShotsJoined += unreadGame.hasRecord ? 1 : 0;
            rowShotsByRecord += judged.isFromRecord ? 1 : 0;
            recoveringShots += judged.verdict == HudShotVerdict::Recovering ? 1 : 0;
            int tallyTick = TallyTick(unreadTick, unread.tick);
            HudTallyRecord record = firstShotTally.Record(player, tallyTick, currentRound, judged.verdict, true,
                                                          shotTracker.LastShotStart(), shotWindowTicks);
            listShot(unread.tick, judged.verdict, unread.shots);
            HudShotRow row;
            row.tick = tallyTick;
            row.steamId = snapshot.steamId;
            row.round = currentRound;
            row.shots = unread.shots;
            row.speed = unread.isTickRead ? unread.speed : -1.f;
            row.threshold = unread.threshold;
            row.isOnGround = -1;
            row.verdict = HudShotVerdictName(judged.verdict);
            row.source = unread.hasGame ? "record" : "watched";
            row.verdictSource = VerdictSource(judged.isFromRecord);
            row.cause = HudFreshCauseName(judged.freshCause);
            row.facts = HudFactsSourceName(unreadFacts);
            row.record = record == HudTallyRecord::Added      ? "added"
                         : record == HudTallyRecord::Replaced ? "replaced"
                                                              : "duplicate";
            row.lastShotTime = unread.lastShotTime;
            row.simulationTime = unread.simulationTime;
            row.isTickRead = unread.isTickRead;
            HudCsvWriteShotRow(row);
        }
        heldUnreadShots.clear();
        panelFrame.shots = shotTracker;
    }
    panelFrame.firstShots = firstShotTally.Count(player, tick, currentRound, isWarmup);
    snapshot.round = currentRound;
    snapshot.firstShots = panelFrame.firstShots;
    panelFrame.tickInterval = tickInterval;
    panelFrame.tickFraction = tickClock.Fraction();
    NoteShownForLogs();
    DumpGraph(tick);
    HudPublishPanelFrame(panelFrame);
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

// One weapon entity's magazine and last shot time (hud_shots.h), found by the handle's entry index.
struct MagazineReading {
    int32_t clip = -1;
    bool hasLastShotTime = false;
    float lastShotTime = 0.f;
};

static bool ReadMagazine(uint8_t* entitySystem, CEntityHandle weapon, MagazineReading* reading) {
    CEntityIdentity* identity = GetEntityIdentity(entitySystem, weapon.GetEntryIndex());
    if (identity == NULL || !ReadField(identity->m_pInstance, FIELD_HUD_CLIP, &reading->clip)) {
        return false;
    }
    reading->hasLastShotTime = ReadField(identity->m_pInstance, FIELD_HUD_LAST_SHOT_TIME, &reading->lastShotTime);
    return true;
}

// What places one pawn's shots of an update on their own ticks (HudShotUpdate): the shot counted before the update and
// the weapon's cycle. isOneWeapon false: the weapon put away and the active one both fired, each keeping only its
// newest time, so the shots go on the newest one's tick, as before.
struct ShotPlacement {
    float previousShotTime = -1.f;
    float cycle = -1.f;
    bool isOneWeapon = true;
};

// The weapon's cycle at this update (HudShotCycle), -1 unknown. Not for burst fire (FAMAS, Glock), whose next attack
// waits for the burst's end while its shots come closer, nor the R8, whose shot waits for its hammer.
static float ReadCycle(uint8_t* entitySystem, CEntityHandle weapon, float lastShotTime) {
    CEntityIdentity* identity = GetEntityIdentity(entitySystem, weapon.GetEntryIndex());
    int32_t nextTick = 0;
    float ratio = 0.f;
    if (identity == NULL || !ReadField(identity->m_pInstance, FIELD_HUD_NEXT_ATTACK_TICK, &nextTick) ||
        !ReadField(identity->m_pInstance, FIELD_HUD_NEXT_ATTACK_RATIO, &ratio)) {
        return -1.f;
    }
    const char* name = ReadDesignerName(identity);
    if (name == NULL || strcmp(name, "weapon_revolver") == 0) {
        return -1.f;
    }
    int32_t mode = -1;
    bool canBurst = strcmp(name, "weapon_famas") == 0 || strcmp(name, "weapon_glock") == 0;
    if (canBurst && !(ReadField(identity->m_pInstance, FIELD_HUD_WEAPON_MODE, &mode) && mode == 0)) {
        return -1.f;
    }
    return HudShotCycle(lastShotTime, nextTick, ratio, tickInterval);
}

// One pawn's shots at this network update, from its active weapon's magazine. A shot fired on the tick the player
// switched weapons (to a grenade or the knife, or an AWP quick-switch) went down in the magazine of the weapon put
// away, so that one is read once more first: an AK-47 shot followed by a grenade on the same tick was lost otherwise
// (4 Nov 2026).
static int CountPawnShots(HudShotDetector& detector, uint8_t* entitySystem, int tick, int pawnIndex,
                          CEntityHandle weapon, uint32_t* firedWeapon = NULL, float* lastShotTime = NULL,
                          ShotPlacement* placement = NULL) {
    int shots = 0;
    MagazineReading magazine;
    if (lastShotTime != NULL) {
        *lastShotTime = -1.f;
    }
    if (firedWeapon != NULL) {
        *firedWeapon = weapon.ToInt();
    }
    if (placement != NULL) {
        *placement = ShotPlacement();
    }
    if (detector.IsFollowing(pawnIndex) && detector.Weapon() != weapon.ToInt() &&
        ReadMagazine(entitySystem, CEntityHandle(detector.Weapon()), &magazine)) {
        uint32_t putAway = detector.Weapon();
        shots +=
            detector.Update(tick, pawnIndex, putAway, magazine.clip, magazine.hasLastShotTime, magazine.lastShotTime);
        if (shots > 0 && firedWeapon != NULL) {
            *firedWeapon = putAway;
        }
        if (shots > 0 && lastShotTime != NULL && magazine.hasLastShotTime) {
            *lastShotTime = magazine.lastShotTime;
        }
        if (shots > 1 && placement != NULL && magazine.hasLastShotTime) {
            placement->previousShotTime = detector.PreviousShotTime();
            placement->cycle = ReadCycle(entitySystem, CEntityHandle(putAway), magazine.lastShotTime);
        }
    }
    magazine = MagazineReading();
    if (!ReadMagazine(entitySystem, weapon, &magazine)) {
        detector.Reset();
        return shots;
    }
    int current = detector.Update(tick, pawnIndex, weapon.ToInt(), magazine.clip, magazine.hasLastShotTime,
                                  magazine.lastShotTime);
    if (current > 0 && lastShotTime != NULL && magazine.hasLastShotTime) {
        *lastShotTime = magazine.lastShotTime;
    }
    if (current > 0 && placement != NULL) {
        if (shots > 0) {
            placement->isOneWeapon = false;
        } else if (current > 1 && magazine.hasLastShotTime) {
            placement->previousShotTime = detector.PreviousShotTime();
            placement->cycle = ReadCycle(entitySystem, weapon, magazine.lastShotTime);
        }
    }
    return shots + current;
}

// Fire held on the 64 ticks up to `to`, for placing shots (HudShotUpdate).
static void ReadFireTicks(int playerSlot, int to, HudShotUpdate* update) {
    constexpr uint64_t kFireButton = 0x1;  // IN_ATTACK
    update->fireFrom = to - 63;
    update->fireHeld = 0;
    update->fireKnown = 0;
    for (int i = 0; i < 64; i++) {
        uint64_t buttons = 0;
        if (HudKeysAt(playerSlot, update->fireFrom + i, &buttons)) {
            update->fireKnown |= 1ull << i;
            update->fireHeld |= (buttons & kFireButton) != 0 ? 1ull << i : 0;
        }
    }
}

static uint64_t MovementTicks(int playerSlot, int from, int to);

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
    ReadFireTicks(playerSlot, HudShotTickFromTime(lastShotTime, tickInterval, tickWithout), &update);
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
    if (!states.Around(tick, before, after) || after->tick - before->tick > 64) {
        return false;
    }
    *verdict = HudShotVerdict::Unknown;
    bool isFirst = true;
    for (int t = first; t <= last; t++) {
        HudStateSample b, a;
        if (!states.Around(t, &b, &a) || a.tick - b.tick > 64) {
            *verdict = HudShotVerdict::Unknown;
            return true;
        }
        HudShotVerdict v = HudShotVerdictBetween(b, a, t, MovementTicks(playerSlot, b.tick, a.tick));
        if (!isFirst && v != *verdict) {
            *verdict = HudShotVerdict::Unknown;
            return true;
        }
        *verdict = v;
        isFirst = false;
    }
    return true;
}

// The pawn's aim punch fields (m_pAimPunchServices), for Rule P (hud_game_shot.h): the hit punch's base angle and tick,
// and the own recoil's base tick and interpolation amount, which a shot writes half a tick after its attack.
static void ReadAimPunch(const uint8_t* pawn, HudGameTick* state) {
    state->hasPunch = false;
    const uint8_t* services = NULL;
    if (!ReadField(pawn, FIELD_HUD_AIM_PUNCH_SERVICES, &services) || !IsPlausiblePointer(services)) {
        return;
    }
    float angle[3];
    int32_t baseTick = 0;
    int32_t recoilTick = 0;
    float recoilInterp = 0.f;
    if (!ReadField(services, FIELD_HUD_PUNCH_BASE_ANGLE, &angle) ||
        !ReadField(services, FIELD_HUD_PUNCH_BASE_TICK, &baseTick) ||
        !ReadField(services, FIELD_HUD_RECOIL_BASE_TICK, &recoilTick) ||
        !ReadField(services, FIELD_HUD_RECOIL_BASE_INTERP, &recoilInterp) || !std::isfinite(angle[0]) ||
        !std::isfinite(angle[1]) || !std::isfinite(angle[2]) || !std::isfinite(recoilInterp)) {
        return;
    }
    memcpy(state->punchAngle, angle, sizeof(angle));
    state->punchBaseTick = baseTick;
    state->recoilBaseTick = recoilTick;
    state->recoilBaseInterp = recoilInterp;
    state->hasPunch = true;
}

// A pawn's state at this network update (G15): the tick of its simulation time, its networked speed, ground state
// and its active weapon's limit. Invalid when the demo's networked speed isn't trusted (old demos): those shots keep
// the frame's tick. game: what the shot rules read of the same tick (hud_game_shot.h), when asked for: the weapon held
// and its mode, its accuracy penalty, the aim punch.
static HudStateSample ReadStateSample(uint8_t* entitySystem, const uint8_t* pawn, CEntityHandle weapon,
                                      HudGameTick* game = NULL) {
    HudStateSample sample;
    float simulationTime = 0.f;
    float velocity[3];
    if (game != NULL) {
        *game = HudGameTick();
    }
    if (pawn == NULL || !isNetworkedVelocityTrusted || IsDeltaForced() ||
        !ReadField(pawn, FIELD_HUD_SIMULATION_TIME, &simulationTime) ||
        !ReadNetworkVelocity(pawn, FIELD_HUD_SERVER_VELOCITY, velocity)) {
        return sample;
    }
    sample.tick = (int)std::lround(simulationTime / tickInterval);
    sample.speed = std::sqrt(velocity[0] * velocity[0] + velocity[1] * velocity[1]);
    sample.isOnGround = ReadIsOnGround(pawn);
    sample.isCrouched = ReadIsCrouched(pawn);
    PawnReading reading;
    reading.pawn = pawn;
    ReadWeaponAt(entitySystem, weapon, &reading);
    bool isScoped = false;
    reading.isScoped = ReadField(pawn, FIELD_HUD_IS_SCOPED, &isScoped) ? (isScoped ? 1 : 0) : -1;
    WeaponLimit limit = LimitOf(reading);
    sample.limit = {limit.showsThreshold, limit.threshold};
    sample.isValid = true;
    if (game != NULL) {
        game->tick = sample.tick;
        game->isOnGround = (int8_t)sample.isOnGround;
        game->isCrouched = (int8_t)sample.isCrouched;
        bool isWeaponRead = reading.weapon != NULL || reading.weaponDefinitionIndex > 0;
        game->itemDef = reading.weapon != NULL              ? reading.weapon->itemDefinitionIndex
                        : reading.weaponDefinitionIndex > 0 ? (uint16_t)reading.weaponDefinitionIndex
                                                            : 0;
        game->modeIndex = (int8_t)(!isWeaponRead ? -1 : HudGameModeIndex(reading.weapon, limit.modeIndex));
        game->hasPenalty = reading.hasAccuracyPenalty && std::isfinite(reading.accuracyPenalty);
        game->penalty = reading.accuracyPenalty;
        game->hasRecoilIndex = reading.hasRecoilIndex && std::isfinite(reading.recoilIndex);
        game->recoilIndex = reading.recoilIndex;
        game->hasSpeed = true;
        game->speed = sample.speed;
        ReadAimPunch(pawn, game);
    }
    return sample;
}

// Bit i: a movement key was held, or may have been, on tick from + 1 + i (in the user commands' numbering, the same
// as the simulation time's).
static uint64_t MovementTicks(int playerSlot, int from, int to) {
    uint64_t bits = 0;
    for (int tick = from + 1; tick <= to && tick - from - 1 < 64; tick++) {
        uint64_t buttons = 0;
        if (!HudKeysAt(playerSlot, tick, &buttons) || (buttons & kMovementButtons) != 0) {
            bits |= 1ull << (tick - from - 1);
        }
    }
    return bits;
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
    if (states.IsTickByTick() || !states.Around(shotTick, before, after) || after->tick - before->tick > 64) {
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
    bool isStateAhead = spectatedRollbackTick != -1 && spectatedNewestTick - spectatedRollbackTick <= 128;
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
        int newestTick = newest != NULL ? newest->tick : spectatedNewestTick;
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
        if ((ticksBefore > 0 || isSpan) && ticksBefore >= 0 && ticksBefore <= 64 &&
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
        } else if (isSpan && ticksBefore >= 0 && ticksBefore <= 64) {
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
        } else if (ticksBefore <= 64) {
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
            identity != NULL && controller.isAlive ? FindPawn(entitySystem, identity) : NULL;
        int pawnIndex = pawnIdentity != NULL ? pawnIdentity->GetEntityIndex().Get() : 0;
        if (pawnIdentity == NULL) {
            other = OtherPlayer();
            otherClockDead[(size_t)slot] = true;
            continue;
        }
        HudRecoveryClock& clock = otherClocks[(size_t)slot];
        if (otherClockDead[(size_t)slot]) {
            clock.Clear();  // alive again: another life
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
        if (!ReadActiveWeaponHandle(pawn, &weaponHandle)) {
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
        int32_t weaponMode = 0;
        bool isScoped = false;
        other.weapon = weaponHandle.ToInt();
        other.weaponMode = weaponIdentity != NULL &&
                                   ReadField(weaponIdentity->m_pInstance, FIELD_HUD_WEAPON_MODE, &weaponMode) &&
                                   (weaponMode == 0 || weaponMode == 1)
                               ? weaponMode
                               : -1;
        other.isScoped = ReadField(pawn, FIELD_HUD_IS_SCOPED, &isScoped) ? (isScoped ? 1 : 0) : -1;
        // The reading before this one: without this update's shots (no TrueView for players not spectated).
        const HudStateSample* previous = other.states.Newest();
        int tickWithout = previous != NULL && previousWeapon == firedWeapon ? previous->tick : -1;
        HudGameTick gameTick;
        HudStateSample sample = ReadStateSample(entitySystem, pawn, weaponHandle, &gameTick);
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

        PawnReading reading;
        if (!ReadPawn(entitySystem, identity, &reading)) {
            continue;
        }
        // Judged by the weapon that fired, with its mode and scope as they were before the shot.
        PawnReading fired = reading;
        if (firedWeapon != weaponHandle.ToInt()) {
            ReadWeaponAt(entitySystem, CEntityHandle(firedWeapon), &fired);
        }
        if (previousWeapon == firedWeapon) {
            fired.weaponMode = previousMode;
            fired.isScoped = previousScoped;
        }
        WeaponLimit limit = LimitOf(fired);
        if (!limit.showsThreshold) {
            continue;
        }
        float speed = -1.f;
        if (reading.hasServerVelocity && isNetworkedVelocityTrusted && !IsDeltaForced()) {
            speed = std::sqrt(reading.serverVelocity[0] * reading.serverVelocity[0] +
                              reading.serverVelocity[1] * reading.serverVelocity[1]);
        }
        HudShotVerdict verdict =
            speed >= 0.f ? HudShotVerdictFor(speed, limit.threshold, reading.isOnGround) : HudShotVerdict::Unknown;
        // A shot on a tick the game didn't read, or after skipped ticks (G15): judged from the readings around it.
        HudStateSample before, after;
        int ticksBefore = TicksBeforeReading(other.states, lastShotTime, &before, &after);
        bool isTickRead = true;
        if (ticksBefore >= 0) {
            int shotTick = other.states.Newest()->tick - ticksBefore;
            verdict = HudShotVerdictBetween(before, after, shotTick, MovementTicks(slot, before.tick, after.tick));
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
            pending.player = PlayerKey(controller.steamId, controller.entityIndex);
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
            if (game.isJudged) {
                pending.verdict = game.verdict;
            }
            HudFreshPenalty fresh;
            pending.start = clock.Shot(clockTick, fired.weapon, fired.weaponMode == 1 ? 1 : 0, shot.shots, tickInterval,
                                       &game, &fresh);
            pending.verdict = HudFreshVerdict(pending.verdict, pending.start, fresh);
            bool isRecovering = pending.verdict == HudShotVerdict::Recovering;
            pending.row.verdict = HudShotVerdictName(pending.verdict);
            pending.row.verdictSource = VerdictSource(game.isJudged);
            pending.row.cause = isRecovering ? HudFreshCauseName(fresh.cause) : "";
            tallyShotsJudged++;
            tallyShotsJoined += game.hasRecord ? 1 : 0;
            tallyShotsByRecord += game.isJudged ? 1 : 0;
            recoveringShots += isRecovering ? 1 : 0;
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
    if (!ReadShownTick(entitySystem, snapshot.steamId, PawnReading(), &frameShownTick)) {
        frameShownTick = -1;
    }
    for (PendingOtherShot& pending : pendingOtherShots) {
        if (pending.shotTick >= 0 && frameShownTick >= pending.shotTick && frameShownTick - pending.shotTick <= 64) {
            pending.ticksBefore = frameShownTick - pending.shotTick;
        }
        int tallyTick = TallyTick(pending.shotTick, tick - pending.ticksBefore);
        HudTallyRecord record = firstShotTally.Record(pending.player, tallyTick, currentRound, pending.verdict, false,
                                                      pending.start, pending.windowTicks);
        pending.row.tick = tallyTick;
        pending.row.round = currentRound;
        pending.row.record = record == HudTallyRecord::Added ? "added" : "duplicate";
        HudCsvWriteShotRow(pending.row);
    }
    pendingOtherShots.clear();
}

// Shots only their record has (hud_fire_bullets.h): one fired on the tick its shooter died, whose weapon is dropped in
// the same update, and a Glock burst's second and third bullets, which don't move m_fLastShotTime. The shot report,
// the history file and the shot index count them (spec section 4), so watching does too: once the newest tick read is
// kHudRecordOnlyDelayTicks past a record that no shot the magazine showed claims, it's a shot, judged by Rules V, F
// and P from the shooter's ticks kept (a death-tick shot by the tick before's ground, stance and speed). The spectated
// player's go to the shot row and the tally (pendingRecordOnly), everyone else's to the tally. newestTick: the newest
// simulation tick read; isSkipping: fast-forwarding, which isn't watched.
static bool IsDemoSkipping() {
    auto engine = GetEngine();
    auto demo = engine != NULL ? engine->GetDemoPlayer() : NULL;
    return demo == NULL || demo->IsSkipping();
}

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
            CEntityIdentity* pawn = identity != NULL ? FindPawn(entitySystem, identity) : NULL;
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
        HudShotVerdict verdict = game.isJudged  ? game.verdict
                                 : speed >= 0.f ? HudShotVerdictFor(speed, threshold, judgement.isOnGround)
                                                : HudShotVerdict::Unknown;
        int weaponMode = record.mode == 1 ? 1 : 0;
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
        HudFreshPenalty fresh;
        PendingOtherShot pending;
        pending.start = otherClocks[(size_t)slot].Shot(shotTick, weapon, weaponMode, 1, tickInterval, &game, &fresh);
        pending.verdict = HudFreshVerdict(verdict, pending.start, fresh);
        pending.windowTicks = HudRecoveryWindowTicks(weapon, tickInterval);
        pending.player = PlayerKey(shooter->steamId, shooter->entityIndex);
        pending.shotTick = shotTick;
        pending.ticksBefore = newestTick > shotTick ? newestTick - shotTick : 0;
        pending.row.steamId = shooter->steamId;
        pending.row.shots = 1;
        pending.row.speed = speed;
        pending.row.threshold = threshold;
        pending.row.isOnGround = judgement.isOnGround;
        pending.row.verdict = HudShotVerdictName(pending.verdict);
        pending.row.source = "record";
        pending.row.facts = HudFactsSourceName(judgement.source);
        pending.row.verdictSource = VerdictSource(game.isJudged);
        pending.row.cause = pending.verdict == HudShotVerdict::Recovering ? HudFreshCauseName(fresh.cause) : "";
        pending.row.isTickRead = speed >= 0.f;
        tallyShotsJudged++;
        tallyShotsJoined++;
        tallyShotsByRecord += game.isJudged ? 1 : 0;
        recoveringShots += pending.verdict == HudShotVerdict::Recovering ? 1 : 0;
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
    // How far the newest state moved: the latest simulation time among the players (G15 probe). The spectated player
    // is left out: TrueView runs their state ahead (and the shot rules' ticks leave those readings out).
    float latest = -1.f;
    PlayerController controllers[maxPlayerSlots];
    int count = ListPlayerControllers(controllers, maxPlayerSlots);
    for (int i = 0; i < count; i++) {
        CEntityIdentity* identity = FindPlayerController(controllers[i].entityIndex, controllers[i].steamId);
        CEntityIdentity* pawnIdentity = identity != NULL ? FindPawn(entitySystem, identity) : NULL;
        float simulationTime = 0.f;
        if (pawnIdentity != NULL && pawnIdentity->GetEntityIndex().Get() != snapshot.pawnIndex &&
            ReadField(pawnIdentity->m_pInstance, FIELD_HUD_SIMULATION_TIME, &simulationTime) &&
            simulationTime > latest) {
            latest = simulationTime;
        }
    }
    int newestOtherTick = latest > 0.f ? (int)std::lround(latest / tickInterval) : -1;
    CountOtherPlayersShots(entitySystem, newestOtherTick);
    if (latest > 0.f) {
        int stateTick = (int)std::lround(latest / tickInterval);
        if (lastStateTick >= 0 && stateTick >= lastStateTick) {
            int step = stateTick - lastStateTick;
            stateTickSteps[step < 3 ? step : 3]++;
        }
        lastStateTick = stateTick;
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
    if (pawn != NULL && ReadActiveWeaponHandle(pawn, &handle)) {
        networkWeaponPawnIndex = snapshot.pawnIndex;
        networkWeaponHandle = handle;
        if (spectatedStatePawnIndex != snapshot.pawnIndex) {
            spectatedStates.Clear();
            queuedShots.clear();
            spectatedStatePawnIndex = snapshot.pawnIndex;
        }
        HudStateSample sample = ReadStateSample(entitySystem, pawn, handle);
        float ownTime = 0.f;
        if (ReadField(pawn, FIELD_HUD_SIMULATION_TIME, &ownTime)) {
            int ownTick = (int)std::lround(ownTime / tickInterval);
            if (spectatedNewestTick != -1 && ownTick < spectatedNewestTick &&
                spectatedNewestTick - ownTick <= kHudMaxShotUpdateTicks) {
                spectatedRollbackTick = spectatedNewestTick;
            } else if (spectatedNewestTick == -1 || ownTick > spectatedNewestTick ||
                       spectatedNewestTick - ownTick > kHudMaxShotUpdateTicks) {
                spectatedNewestTick = ownTick;
            }
        }
        spectatedStates.Push(sample);
        CountShots(entitySystem, handle);
    } else {
        networkWeaponPawnIndex = 0;
        spectatedStates.Clear();
        queuedShots.clear();
        shotDetector.Reset();
    }

    int isOnGround = pawn != NULL ? ReadIsOnGround(pawn) : -1;
    networkGroundPawnIndex = isOnGround != -1 ? snapshot.pawnIndex : 0;
    networkIsOnGround = isOnGround == 1;
    int isCrouched = pawn != NULL ? ReadIsCrouched(pawn) : -1;
    networkCrouchPawnIndex = isCrouched != -1 ? snapshot.pawnIndex : 0;
    networkIsCrouched = isCrouched == 1;
    float modifier = 1.f;
    bool hasModifier = pawn != NULL && ReadField(pawn, FIELD_HUD_VELOCITY_MODIFIER, &modifier);
    networkModifierPawnIndex = hasModifier ? snapshot.pawnIndex : 0;
    networkModifier = modifier;
    float modifierTime = 0.f;
    networkModifierTick = pawn != NULL && ReadField(pawn, FIELD_HUD_SIMULATION_TIME, &modifierTime)
                              ? (int)std::lround(modifierTime / tickInterval)
                              : -1;

    // After every shot the magazines showed at this update has claimed its record.
    RecordOnlyShots(entitySystem, newestOtherTick >= 0 ? newestOtherTick : spectatedNewestTick, IsDemoSkipping());
}

void HudOnNetworkUpdate() {
    auto start = std::chrono::steady_clock::now();
    UpdateOnNetwork();
    networkUpdateMicroseconds +=
        std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
}

static void UpdateHud() {
    HudCsvOnFrameStart();
    ShowPanelUnlessHidden();

    if (!isPlayingDemo) {
        networkWeaponPawnIndex = 0;
        networkGroundPawnIndex = 0;
        networkCrouchPawnIndex = 0;
        networkModifierPawnIndex = 0;
        hitDetector.Reset();
        shotDetector.Reset();
        pendingShots = 0;
        if (wasPlayingDemo) {
            velocityTracker.Reset();
            hasLoggedRawVelocity = false;
            firstShotTally.Clear();
            steadyLead.Clear();
            for (OtherPlayer& other : otherPlayers) {
                other = OtherPlayer();
            }
            for (size_t i = 0; i < otherClocks.size(); i++) {
                otherClocks[i].Clear();
                otherClockDead[i] = false;
            }
            pendingRecordOnly.clear();
            fireBullets.Clear();
            for (HudGameTicks& ticks : gameTicks) {
                ticks.Clear();
            }
            hasLoggedFireBullets = false;
            loggedRecordOnly = 0;
            lastTickLimitTick = -1;
            pendingOtherShots.clear();
            otherShotsFrameTick = -1;
            gameRulesIndex = -1;
            framesSinceGameRulesSearch = kGameRulesSearchFrames;
            hasLoggedRound = false;
            isNetworkedVelocityTrusted = false;
            // Another demo may follow: nothing kept or lined up belongs to it.
            if (retention != NULL) {
                retention->Clear();
            }
            RequestGraphRestore();
            historyAlignment = HudAlignment();
            historyAlignmentTick = -1;
            hasLoggedAlignmentFailure = false;
            landedShotTick = -1;
            landing.Stop();
            badShotTicksRow = -1;
            landedKill = -1;
            isVictimView = false;
            killTicksRow = -2;
            killTicksCount = 0;
            HudKeysReset();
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
        RunDevCommands();
        StartFollow();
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
            Log("HUD fields: off: players");
        }
        snapshot.isValid = false;
        velocityTracker.Reset();
        PublishPanel(tick);
        return;
    }
    LogHudFields();
    ReadRound(entitySystem);
    if (snapshot.isSkipping) {
        firstShotTally.Break();
        pendingOtherShots.clear();
    } else {
        firstShotTally.Watch(tick, currentRound, isFreezePeriod);
        RecordOtherPlayersShots(entitySystem, tick);
    }

    {
        SectionTimer timer{SectionSpectated};
        snapshot.isValid = UpdateSpectated(entitySystem, tick);
    }
    if (snapshot.isValid && snapshot.velocity.source == HudSpeedSource::Networked && !IsDeltaForced()) {
        isNetworkedVelocityTrusted = true;
    }
    if (!snapshot.isValid) {
        velocityTracker.Reset();
    }
    UpdateFollow();
    // The lead is one per speed (at 4x a tick less than at 1x, 4 Nov 2026), so another speed starts it over. One per
    // demo tick, from its first frame: a frame repeating the tick has the next tick's state already (PublishPanel),
    // a lead one higher, and at 165 fps those are half the frames.
    static float steadyLeadTimeScale = 0.f;
    static int steadyLeadTick = -1;
    if (snapshot.isSkipping || snapshot.timeScale != steadyLeadTimeScale || !steadyLead.Has()) {
        steadyLead.Clear();
        steadyLeadTimeScale = snapshot.isSkipping ? 0.f : snapshot.timeScale;
        steadyLeadTick = -1;
    }
    if (!snapshot.isSkipping && snapshot.isValid && shownTick != -1 && !snapshot.isPaused && tick != steadyLeadTick) {
        steadyLead.Add(shownTick - tick);
        steadyLeadTick = tick;
    }
    // Ticks skipped: the shot row's timings around them aren't known to the tick (HudShotTracker::MarkGap). Judged on
    // the tick on screen: with TrueView the network readings jump ahead by 2 or 3 ticks all the time, and every
    // burst's timing was dropped (FURIA vs NaVi, 4 Nov 2026).
    if (snapshot.isValid && shownTick != -1) {
        if (lastGapShownTick != -1 && shownTick - lastGapShownTick > 1 && shownTick - lastGapShownTick <= 64) {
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
            int simTick = (int)std::lround(shot.simulationTime / tickInterval);
            if (shownTick >= simTick && shownTick - simTick <= 64) {
                shot.ticksBefore = shownTick - simTick;
                pendingUnreadShots.push_back(shot);
            }
        }
    }
    pendingRecordOnly.clear();
    // Shots go with the frame after the network update that showed them, the one whose speed came from that update.
    // Fast-forwarding isn't watched, so its shots are dropped.
    snapshot.shots = snapshot.isValid && !snapshot.isSkipping ? pendingShots : 0;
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
        UpdateBadShots(tick);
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
        Log("HUD update: %.1f us average, %.1f us max over %d frames, %d unreadable probes%s",
            updateTotalMicroseconds / updateFrames, updateMaxMicroseconds, updateFrames, HudTakeProbeFaultCount(),
            HudCsvIsEnabled() ? " (CSV logging on)" : "");
        Log("HUD update breakdown per frame: entity system %.1f us, spectated %.1f us, logs %.1f us, publish %.1f us, "
            "network update %.1f us",
            sectionMicroseconds[SectionEntitySystem] / updateFrames,
            sectionMicroseconds[SectionSpectated] / updateFrames, sectionMicroseconds[SectionLogs] / updateFrames,
            sectionMicroseconds[SectionPublish] / updateFrames, networkUpdateMicroseconds / updateFrames);
        Log("HUD network updates: %d over %d frames; newest state moved 0 ticks %d, 1 tick %d, 2 ticks %d, 3+ ticks %d",
            networkUpdates, updateFrames, stateTickSteps[0], stateTickSteps[1], stateTickSteps[2], stateTickSteps[3]);
        // The game's own records of the shots (hud_game_shot.h): how many came, and how many shots found theirs and
        // were judged by it, the shot row's and everyone else's (the first-shot tally).
        Log("HUD game shots: %d FireBullets records (%d unreadable); shot row %d shots, %d with a record, %d judged by "
            "it; tally %d shots, %d with a record, %d judged by it; %d recovering; %d only from their record (%d on "
            "the "
            "tick the shooter died); facts: %d from the history file, %d live with Extra's attack time, %d live",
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
