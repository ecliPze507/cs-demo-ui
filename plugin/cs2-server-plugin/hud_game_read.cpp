#include "hud_game_read.h"

#include <google/protobuf/message_lite.h>

#include <cmath>

#include "entity_system.h"
#include "hud_dev.h"
#include "hud_input_bits.h"
#include "hud_keys.h"
#include "hud_ticks.h"
#include "hud_velocity.h"
#include "log.h"
#include "player_controllers.h"
#include "player_slots.h"

// CNetworkedQuantizedFloat isn't in the client schema. The T1 raw dump (build 14193) shows each one holding its float
// value at offset 0: m_vecServerVelocity read -144.30 at m_vecX (+0x10) and -5.98 at m_vecY (+0x18) while the pawn
// moved at about that speed. Used only when the schema doesn't give the offset.
constexpr int kQuantizedFloatValueFallbackOffset = 0;

// The HUD's fields come last in SCHEMA_FIELDS (schema.h).
#define HUD_COUNT_FIELD(id, className, fieldName, isOptional) +1
constexpr int kHudFirstSchemaField = FIELD_COUNT - (0 HUD_SCHEMA_FIELDS(HUD_COUNT_FIELD));
#undef HUD_COUNT_FIELD

static HudFieldStatus LogHudFields() {
    for (int i = kHudFirstSchemaField; i < FIELD_COUNT; i++) {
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
    HudFieldStatus status = HudFieldStatusFor(found);
    // The launcher reads this line and says it in its window (launcher/core/status.cpp).
    char line[96];
    HudFormatFieldsLog(status, line, sizeof(line));
    Log("%s", line);
    return status;
}

// Read and logged once (a static with a run-time initializer would make server.dll depend on the build folder).
static bool hasFieldStatus = false;
static HudFieldStatus fieldStatus;

const HudFieldStatus& HudReadFieldStatus() {
    if (!hasFieldStatus) {
        fieldStatus = LogHudFields();
        hasFieldStatus = true;
    }
    return fieldStatus;
}

// A CNetworkVelocityVector field: its three CNetworkedQuantizedFloat values.
static bool HudReadNetworkVelocity(const uint8_t* pawn, SchemaFieldId field, float out[3]) {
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
        if (!HudReadAt(pawn, base + axes[axis] + value, &out[axis])) {
            return false;
        }
    }

    return true;
}

static bool hasLoggedRawVelocity = false;

void HudLogRawVelocityOnce(const uint8_t* pawn, float deltaSpeed) {
    if (hasLoggedRawVelocity || deltaSpeed < 100.f) {
        return;
    }
    hasLoggedRawVelocity = true;

    const SchemaFieldId fields[] = {FIELD_HUD_SERVER_VELOCITY, FIELD_HUD_CLIENT_VELOCITY};
    for (SchemaFieldId field : fields) {
        float raw[11];
        if (!HudReadAt(pawn, GetSchemaOffset(field), &raw)) {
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
    if (originOffset != -1 && HudReadField(pawn, FIELD_GAME_SCENE_NODE, &sceneNode) && IsPlausiblePointer(sceneNode) &&
        HudReadAt(sceneNode, originOffset, &raw) && HudReadField(sceneNode, FIELD_SCENE_NODE_ABS_ORIGIN, &absOrigin)) {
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

CEntityIdentity* HudFindPawn(uint8_t* entitySystem, const CEntityIdentity* controller) {
    // m_hPawn moves to the observer pawn while the player is dead, m_hPlayerPawn keeps the player's own pawn.
    const SchemaFieldId pawnFields[] = {FIELD_CONTROLLER_PLAYER_PAWN, FIELD_CONTROLLER_PAWN};
    for (SchemaFieldId pawnField : pawnFields) {
        CEntityHandle handle;
        if (!HudReadField(controller->m_pInstance, pawnField, &handle) || !handle.IsValid()) {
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

int HudReadWeaponMode(const uint8_t* weapon) {
    int32_t mode = 0;
    return HudReadField(weapon, FIELD_HUD_WEAPON_MODE, &mode) && (mode == 0 || mode == 1) ? mode : -1;
}

int HudReadIsScoped(const uint8_t* pawn) {
    bool isScoped = false;
    return HudReadField(pawn, FIELD_HUD_IS_SCOPED, &isScoped) ? (isScoped ? 1 : 0) : -1;
}

// The entity's designer name ("weapon_ak47", "cs_gamerules"), NULL when it can't be read.
static const char* HudReadDesignerName(const CEntityIdentity* identity) {
    const char* name = identity->GetClassname();
    return IsReadableMemory(name, 1) ? name : NULL;
}

bool HudEngineMessageBytes(const void* engineMessage, std::string* bytes) {
    return engineMessage != nullptr &&
           ((const google::protobuf::MessageLite*)engineMessage)->SerializePartialToString(bytes);
}

bool HudReadActiveWeaponHandle(const uint8_t* pawn, CEntityHandle* handle) {
    void* weaponServices = NULL;
    return HudReadField(pawn, FIELD_HUD_WEAPON_SERVICES, &weaponServices) && IsPlausiblePointer(weaponServices) &&
           HudReadField(weaponServices, FIELD_HUD_ACTIVE_WEAPON, handle) && handle->IsValid();
}

// The spectated pawn as the last network update left it (HudCaptureSpectated).
struct NetworkCapture {
    int weaponPawnIndex = 0;
    CEntityHandle weaponHandle;
    int groundPawnIndex = 0;
    bool isOnGround = false;
    int crouchPawnIndex = 0;
    bool isCrouched = false;
    int modifierPawnIndex = 0;
    float modifier = 1.f;
    int modifierTick = -1;  // the tick of the reading's own state: TrueView hands some over ahead (hud_hits.h)
};
static NetworkCapture capture;
// The spectated player's newest simulation tick at the network updates, and the last one where it went back a few
// ticks: TrueView running their state ahead of the tick on screen and back.
static int spectatedNewestTick = -1;
static int spectatedRollbackTick = -1;

// m_hGroundEntity set: 1, 0, -1 unknown.
static int HudReadIsOnGround(const uint8_t* pawn) {
    CEntityHandle groundEntity;
    if (HudIsGroundUnknownForced() || !HudReadField(pawn, FIELD_HUD_GROUND_ENTITY, &groundEntity)) {
        return -1;
    }
    return groundEntity.IsValid() ? 1 : 0;
}

constexpr uint32_t kFlDucking = 1u << 1;

// Crouched for the gun's recovery: the pawn's FL_DUCKING, the tick's own, as the game times recovery by it (of the
// ticks it changed on, 4,358 decayed at the rate it gives and 3 at the tick before's, docs/validation.md finding 39).
// 1, 0, -1 unknown.
static int HudReadIsCrouched(const uint8_t* pawn) {
    uint32_t flags = 0;
    if (!HudReadField(pawn, FIELD_HUD_FLAGS, &flags)) {
        return -1;
    }
    return (flags & kFlDucking) != 0 ? 1 : 0;
}

static void ReadWeapon(uint8_t* entitySystem, HudPawnReading* reading) {
    CEntityHandle weaponHandle;
    if (!HudReadActiveWeaponHandle(reading->pawn, &weaponHandle)) {
        return;
    }
    if (reading->pawnIndex != 0 && reading->pawnIndex == capture.weaponPawnIndex) {
        weaponHandle = capture.weaponHandle;
    }
    HudReadWeaponAt(entitySystem, weaponHandle, reading);
}

void HudReadWeaponAt(uint8_t* entitySystem, CEntityHandle weaponHandle, HudPawnReading* reading) {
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
        HudReadAt(weapon, attributeManager + item + definitionIndex, &itemDefinitionIndex)) {
        reading->weaponDefinitionIndex = itemDefinitionIndex;
        reading->weapon = FindHudWeapon(itemDefinitionIndex);
    }

    reading->designerName = HudReadDesignerName(weaponIdentity);
    if (reading->weapon == NULL) {
        reading->weapon = FindHudWeaponByClassName(reading->designerName);
    }

    reading->weaponMode = HudReadWeaponMode(weapon);
    reading->hasAccuracyPenalty = HudReadField(weapon, FIELD_HUD_ACCURACY_PENALTY, &reading->accuracyPenalty);
    reading->hasRecoilIndex = HudReadField(weapon, FIELD_HUD_RECOIL_INDEX, &reading->recoilIndex);
}

bool HudReadPawn(uint8_t* entitySystem, const CEntityIdentity* controller, HudPawnReading* reading) {
    CEntityIdentity* pawnIdentity = HudFindPawn(entitySystem, controller);
    if (pawnIdentity == NULL) {
        return false;
    }
    reading->pawn = (const uint8_t*)pawnIdentity->m_pInstance;
    reading->pawnIndex = pawnIdentity->GetEntityIndex().Get();

    uint8_t lifeState = 0;
    bool controllerAlive = true;
    if (HudReadField(reading->pawn, FIELD_HUD_LIFE_STATE, &lifeState)) {
        reading->isAlive = lifeState == 0;
    } else {
        reading->isAlive =
            !HudReadField(controller->m_pInstance, FIELD_PAWN_IS_ALIVE, &controllerAlive) || controllerAlive;
    }

    const uint8_t* sceneNode = NULL;
    if (!HudReadField(reading->pawn, FIELD_GAME_SCENE_NODE, &sceneNode) || !IsPlausiblePointer(sceneNode) ||
        !HudReadField(sceneNode, FIELD_SCENE_NODE_ABS_ORIGIN, &reading->position)) {
        return false;
    }

    // m_vecAbsOrigin is where the pawn is drawn: interpolated, and for the spectated player re-simulated by TrueView,
    // which wobbles it by a few units and made position deltas spike past 400 u/s (T2, Mirage). The network origin is
    // what the server sent. Its CNetworkOriginCellCoordQuantizedVector starts with the decoded position (cells at
    // +0x10, quantized parts from +0x18; logged in-game, build 14194), the same pattern as the velocity vector. Used
    // when it sits within kMaxOriginDisagreement of the rendered origin, as a check that the layout still holds.
    float networkOrigin[3];
    int networkOriginOffset = GetSchemaOffset(FIELD_HUD_NETWORK_ORIGIN);
    if (networkOriginOffset != -1 && HudReadAt(sceneNode, networkOriginOffset, &networkOrigin) &&
        IsCloseOrigin(networkOrigin, reading->position)) {
        memcpy(reading->position, networkOrigin, sizeof(networkOrigin));
        reading->isNetworkPosition = true;
    }

    reading->hasSimulationTime = HudReadField(reading->pawn, FIELD_HUD_SIMULATION_TIME, &reading->simulationTime);
    uint8_t interpolationFrame = 0;
    reading->interpolationFrame =
        HudReadField(reading->pawn, FIELD_HUD_INTERPOLATION_FRAME, &interpolationFrame) ? interpolationFrame : -1;
    reading->hasServerVelocity =
        HudReadNetworkVelocity(reading->pawn, FIELD_HUD_SERVER_VELOCITY, reading->serverVelocity);
    reading->hasClientVelocity =
        HudReadNetworkVelocity(reading->pawn, FIELD_HUD_CLIENT_VELOCITY, reading->clientVelocity);
    reading->hasAbsVelocity = HudReadField(reading->pawn, FIELD_HUD_ABS_VELOCITY, &reading->absVelocity);

    reading->isScoped = HudReadIsScoped(reading->pawn);
    reading->hasVelocityModifier = HudReadField(reading->pawn, FIELD_HUD_VELOCITY_MODIFIER, &reading->velocityModifier);
    reading->isOnGround = HudReadIsOnGround(reading->pawn);
    if (reading->pawnIndex != 0 && reading->pawnIndex == capture.groundPawnIndex) {
        reading->isOnGround = capture.isOnGround ? 1 : 0;
    }
    // As the demo sent it, like the ground state: TrueView re-simulates the spectated pawn's crouch too.
    reading->isCrouched = HudReadIsCrouched(reading->pawn);
    if (reading->pawnIndex != 0 && reading->pawnIndex == capture.crouchPawnIndex) {
        reading->isCrouched = capture.isCrouched ? 1 : 0;
    }
    if (reading->pawnIndex != 0 && reading->pawnIndex == capture.modifierPawnIndex) {
        reading->hasVelocityModifier = true;
        reading->velocityModifier = capture.modifier;
        reading->velocityModifierTick = capture.modifierTick;
    }

    ReadWeapon(entitySystem, reading);
    return true;
}

// The game rules entity (cs_gamerules), found by its designer name and looked for again when the cached index stops
// matching. A search walks every entity slot, so it runs at most once every kGameRulesSearchFrames frames.
constexpr int kGameRulesSearchFrames = 64;
constexpr int kGameRulesMaxIndex = 8192;
static int gameRulesIndex = -1;
static int framesSinceGameRulesSearch = kGameRulesSearchFrames;
static bool hasLoggedRound = false;

static bool IsGameRulesProxy(const CEntityIdentity* identity) {
    const char* name = HudReadDesignerName(identity);
    return name != NULL && strcmp(name, "cs_gamerules") == 0;
}

HudRound HudReadRound(uint8_t* entitySystem) {
    HudRound round;
    CEntityIdentity* proxy = gameRulesIndex >= 0 ? GetEntityIdentity(entitySystem, gameRulesIndex) : NULL;
    if (proxy == NULL || !IsGameRulesProxy(proxy)) {
        proxy = NULL;
        gameRulesIndex = -1;
        if (++framesSinceGameRulesSearch < kGameRulesSearchFrames) {
            return round;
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
            return round;
        }
    }

    const void* rules = NULL;
    if (!HudReadField(proxy->m_pInstance, FIELD_HUD_GAME_RULES, &rules) || !IsPlausiblePointer(rules)) {
        return round;
    }
    bool isStartCount = GetSchemaOffset(FIELD_HUD_ROUND_START_COUNT) != -1;
    uint8_t startCount = 0;
    int32_t roundsPlayed = 0;
    if (isStartCount ? HudReadField(rules, FIELD_HUD_ROUND_START_COUNT, &startCount)
                     : HudReadField(rules, FIELD_HUD_TOTAL_ROUNDS_PLAYED, &roundsPlayed) && roundsPlayed >= 0) {
        round.number = isStartCount ? startCount : roundsPlayed;
    }
    bool warmup = false;
    round.isWarmup = HudReadField(rules, FIELD_HUD_WARMUP_PERIOD, &warmup) && warmup;
    bool freeze = false;
    round.isFreezePeriod = HudReadField(rules, FIELD_HUD_FREEZE_PERIOD, &freeze) && freeze;
    if (!hasLoggedRound && round.number != -1) {
        hasLoggedRound = true;
        Log("HUD: round counter %s = %d (game rules at entity %d)",
            isStartCount ? "m_nRoundStartCount" : "m_totalRoundsPlayed", round.number, gameRulesIndex);
    }
    return round;
}

bool HudReadDrawn(uint8_t* entitySystem, const CEntityIdentity* controller, HudDrawnRow* row) {
    CEntityIdentity* pawnIdentity = HudFindPawn(entitySystem, controller);
    if (pawnIdentity == NULL) {
        return false;
    }
    const uint8_t* pawn = (const uint8_t*)pawnIdentity->m_pInstance;
    row->pawnIndex = pawnIdentity->GetEntityIndex().Get();
    uint8_t lifeState = 0;
    row->isAlive = HudReadField(pawn, FIELD_HUD_LIFE_STATE, &lifeState) && lifeState == 0;

    const uint8_t* sceneNode = NULL;
    if (HudReadField(pawn, FIELD_GAME_SCENE_NODE, &sceneNode) && IsPlausiblePointer(sceneNode)) {
        row->hasAbsOrigin = HudReadField(sceneNode, FIELD_SCENE_NODE_ABS_ORIGIN, &row->absOrigin);
        int networkOriginOffset = GetSchemaOffset(FIELD_HUD_NETWORK_ORIGIN);
        row->hasNetworkOrigin =
            networkOriginOffset != -1 && HudReadAt(sceneNode, networkOriginOffset, &row->networkOrigin);
    }
    row->hasSimulationTime = HudReadField(pawn, FIELD_HUD_SIMULATION_TIME, &row->simulationTime);
    row->hasTickBase = HudReadField(controller->m_pInstance, FIELD_HUD_TICK_BASE, &row->tickBase);
    row->hasClientVelocity = HudReadNetworkVelocity(pawn, FIELD_HUD_CLIENT_VELOCITY, row->clientVelocity);
    row->hasServerVelocity = HudReadNetworkVelocity(pawn, FIELD_HUD_SERVER_VELOCITY, row->serverVelocity);
    return true;
}

bool HudReadShownTick(uint8_t* entitySystem, int spectatedPawnIndex, const HudPawnReading& spectated,
                      float tickInterval, int* tick, bool* isOwn) {
    PlayerController controllers[maxPlayerSlots];
    HudShownTickReading players[maxPlayerSlots];
    int count = ListPlayerControllers(controllers, maxPlayerSlots);
    for (int i = 0; i < count; i++) {
        const PlayerController& controller = controllers[i];
        HudShownTickReading& player = players[i];
        player.isHltv = controller.isHltv;
        player.isAlive = controller.isAlive;
        if (player.isHltv || !player.isAlive) {
            continue;
        }
        CEntityIdentity* identity = FindPlayerController(controller.entityIndex, controller.steamId);
        CEntityIdentity* pawn = identity != NULL ? HudFindPawn(entitySystem, identity) : NULL;
        if (pawn != NULL) {
            player.pawnIndex = pawn->GetEntityIndex().Get();
            player.hasSimulationTime =
                HudReadField(pawn->m_pInstance, FIELD_HUD_SIMULATION_TIME, &player.simulationTime);
        }
    }
    bool own = false;
    bool isFound = HudShownTickOf(players, count, spectatedPawnIndex, spectated.hasSimulationTime,
                                  spectated.simulationTime, tickInterval, tick, &own);
    if (isOwn != nullptr) {
        *isOwn = isFound && own;
    }
    return isFound;
}

bool HudReadMagazine(uint8_t* entitySystem, CEntityHandle weapon, HudMagazineReading* reading) {
    CEntityIdentity* identity = GetEntityIdentity(entitySystem, weapon.GetEntryIndex());
    if (identity == NULL || !HudReadField(identity->m_pInstance, FIELD_HUD_CLIP, &reading->clip)) {
        return false;
    }
    reading->hasLastShotTime = HudReadField(identity->m_pInstance, FIELD_HUD_LAST_SHOT_TIME, &reading->lastShotTime);
    return true;
}

float HudReadCycle(uint8_t* entitySystem, CEntityHandle weapon, float lastShotTime, float tickInterval) {
    CEntityIdentity* identity = GetEntityIdentity(entitySystem, weapon.GetEntryIndex());
    int32_t nextTick = 0;
    float ratio = 0.f;
    if (identity == NULL || !HudReadField(identity->m_pInstance, FIELD_HUD_NEXT_ATTACK_TICK, &nextTick) ||
        !HudReadField(identity->m_pInstance, FIELD_HUD_NEXT_ATTACK_RATIO, &ratio)) {
        return -1.f;
    }
    const char* name = HudReadDesignerName(identity);
    if (name == NULL || strcmp(name, "weapon_revolver") == 0) {
        return -1.f;
    }
    bool canBurst = strcmp(name, "weapon_famas") == 0 || strcmp(name, "weapon_glock") == 0;
    if (canBurst && HudReadWeaponMode((const uint8_t*)identity->m_pInstance) != 0) {
        return -1.f;
    }
    return HudShotCycle(lastShotTime, nextTick, ratio, tickInterval);
}

void HudReadFireTicks(int playerSlot, int to, HudShotUpdate* update) {
    update->fireFrom = to - (kHudTickBits - 1);
    update->fireHeld = 0;
    update->fireKnown = 0;
    for (int i = 0; i < kHudTickBits; i++) {
        uint64_t buttons = 0;
        if (HudKeysAt(playerSlot, update->fireFrom + i, &buttons)) {
            update->fireKnown |= 1ull << i;
            update->fireHeld |= (buttons & kHudInAttack) != 0 ? 1ull << i : 0;
        }
    }
}

// The pawn's aim punch fields (m_pAimPunchServices), for Rule P (hud_game_shot.h): the hit punch's base angle and tick,
// and the own recoil's base tick and interpolation amount, which a shot writes half a tick after its attack.
static void ReadAimPunch(const uint8_t* pawn, HudGameTick* state) {
    state->hasPunch = false;
    const uint8_t* services = NULL;
    if (!HudReadField(pawn, FIELD_HUD_AIM_PUNCH_SERVICES, &services) || !IsPlausiblePointer(services)) {
        return;
    }
    float angle[3];
    int32_t baseTick = 0;
    int32_t recoilTick = 0;
    float recoilInterp = 0.f;
    if (!HudReadField(services, FIELD_HUD_PUNCH_BASE_ANGLE, &angle) ||
        !HudReadField(services, FIELD_HUD_PUNCH_BASE_TICK, &baseTick) ||
        !HudReadField(services, FIELD_HUD_RECOIL_BASE_TICK, &recoilTick) ||
        !HudReadField(services, FIELD_HUD_RECOIL_BASE_INTERP, &recoilInterp) || !std::isfinite(angle[0]) ||
        !std::isfinite(angle[1]) || !std::isfinite(angle[2]) || !std::isfinite(recoilInterp)) {
        return;
    }
    memcpy(state->punchAngle, angle, sizeof(angle));
    state->punchBaseTick = baseTick;
    state->recoilBaseTick = recoilTick;
    state->recoilBaseInterp = recoilInterp;
    state->hasPunch = true;
}

HudStateSample HudReadStateSample(uint8_t* entitySystem, const uint8_t* pawn, CEntityHandle weapon, float tickInterval,
                                  bool isSpeedTrusted, HudGameTick* game) {
    HudStateSample sample;
    float simulationTime = 0.f;
    float velocity[3];
    if (game != NULL) {
        *game = HudGameTick();
    }
    if (pawn == NULL || !isSpeedTrusted || !HudReadField(pawn, FIELD_HUD_SIMULATION_TIME, &simulationTime) ||
        !HudReadNetworkVelocity(pawn, FIELD_HUD_SERVER_VELOCITY, velocity)) {
        return sample;
    }
    sample.tick = HudSimulationTick(simulationTime, tickInterval);
    sample.speed = HudHorizontalSpeed(velocity[0], velocity[1]);
    sample.isOnGround = HudReadIsOnGround(pawn);
    sample.isCrouched = HudReadIsCrouched(pawn);
    HudPawnReading reading;
    reading.pawn = pawn;
    HudReadWeaponAt(entitySystem, weapon, &reading);
    reading.isScoped = HudReadIsScoped(pawn);
    HudWeaponLimit limit = HudLimitOf(reading);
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
        bool isModeKnown = HudIsGameModeKnown(reading.weapon, reading.weaponMode, reading.isScoped);
        game->modeIndex =
            (int8_t)(!isWeaponRead || !isModeKnown ? -1 : HudGameModeIndex(reading.weapon, limit.modeIndex));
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

uint64_t HudMovementTicks(int playerSlot, int from, int to) {
    uint64_t bits = 0;
    for (int tick = from + 1; tick <= to && tick - from - 1 < kHudTickBits; tick++) {
        uint64_t buttons = 0;
        if (!HudKeysAt(playerSlot, tick, &buttons) || (buttons & kHudMovementButtons) != 0) {
            bits |= 1ull << (tick - from - 1);
        }
    }
    return bits;
}

bool HudCaptureSpectated(int pawnIndex, const uint8_t* pawn, float tickInterval, CEntityHandle* weapon) {
    bool hasWeapon = pawn != NULL && HudReadActiveWeaponHandle(pawn, weapon);
    capture.weaponPawnIndex = hasWeapon ? pawnIndex : 0;
    capture.weaponHandle = hasWeapon ? *weapon : CEntityHandle();
    float ownTime = 0.f;
    if (hasWeapon && HudReadField(pawn, FIELD_HUD_SIMULATION_TIME, &ownTime)) {
        int ownTick = HudSimulationTick(ownTime, tickInterval);
        if (spectatedNewestTick != -1 && ownTick < spectatedNewestTick &&
            spectatedNewestTick - ownTick <= kHudMaxShotUpdateTicks) {
            spectatedRollbackTick = spectatedNewestTick;
        } else if (spectatedNewestTick == -1 || ownTick > spectatedNewestTick ||
                   spectatedNewestTick - ownTick > kHudMaxShotUpdateTicks) {
            spectatedNewestTick = ownTick;
        }
    }

    int isOnGround = pawn != NULL ? HudReadIsOnGround(pawn) : -1;
    capture.groundPawnIndex = isOnGround != -1 ? pawnIndex : 0;
    capture.isOnGround = isOnGround == 1;
    int isCrouched = pawn != NULL ? HudReadIsCrouched(pawn) : -1;
    capture.crouchPawnIndex = isCrouched != -1 ? pawnIndex : 0;
    capture.isCrouched = isCrouched == 1;
    float modifier = 1.f;
    bool hasModifier = pawn != NULL && HudReadField(pawn, FIELD_HUD_VELOCITY_MODIFIER, &modifier);
    capture.modifierPawnIndex = hasModifier ? pawnIndex : 0;
    capture.modifier = modifier;
    float modifierTime = 0.f;
    capture.modifierTick = pawn != NULL && HudReadField(pawn, FIELD_HUD_SIMULATION_TIME, &modifierTime)
                               ? HudSimulationTick(modifierTime, tickInterval)
                               : -1;
    return hasWeapon;
}

void HudClearCapture() {
    capture.weaponPawnIndex = 0;
    capture.groundPawnIndex = 0;
    capture.crouchPawnIndex = 0;
    capture.modifierPawnIndex = 0;
}

int HudSpectatedNewestTick() { return spectatedNewestTick; }

bool HudIsStateAhead() { return spectatedRollbackTick != -1 && spectatedNewestTick - spectatedRollbackTick <= 128; }

void HudClearStateAhead() {
    spectatedNewestTick = -1;
    spectatedRollbackTick = -1;
}

void HudGameReadOnDemoStop() {
    HudClearCapture();
    hasLoggedRawVelocity = false;
    gameRulesIndex = -1;
    framesSinceGameRulesSearch = kGameRulesSearchFrames;
    hasLoggedRound = false;
}
