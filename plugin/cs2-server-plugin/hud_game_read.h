#pragma once

#include <cstdint>
#include <cstring>
#include <string>

#include "entity2/entityidentity.h"
#include "hud_csv_rows.h"
#include "hud_fields.h"
#include "hud_game_shot.h"
#include "hud_input_bits.h"
#include "hud_shots.h"
#include "hud_weapon.h"
#include "memory.h"
#include "schema.h"

// Game thread.

template <typename T>
bool HudReadAt(const void* base, int offset, T* out) {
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
bool HudReadField(const void* base, SchemaFieldId field, T* out) {
    return HudReadAt(base, GetSchemaOffset(field), out);
}

const HudFieldStatus& HudReadFieldStatus();

CEntityIdentity* HudFindPawn(uint8_t* entitySystem, const CEntityIdentity* controller);

// engineMessage: CNetMessage::AsProto(), a protobuf MessageLite.
bool HudEngineMessageBytes(const void* engineMessage, std::string* bytes);

bool HudReadActiveWeaponHandle(const uint8_t* pawn, CEntityHandle* handle);
int HudReadIsScoped(const uint8_t* pawn);
int HudReadWeaponMode(const uint8_t* weapon);

struct HudPawnReading {
    const uint8_t* pawn = NULL;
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
    int isScoped = -1;
    bool hasVelocityModifier = false;
    float velocityModifier = 0.f;
    int velocityModifierTick = -1;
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

bool HudReadPawn(uint8_t* entitySystem, const CEntityIdentity* controller, HudPawnReading* reading);
bool HudReadDrawn(uint8_t* entitySystem, const CEntityIdentity* controller, HudDrawnRow* row);
void HudReadWeaponAt(uint8_t* entitySystem, CEntityHandle weaponHandle, HudPawnReading* reading);
inline HudWeaponLimit HudLimitOf(const HudPawnReading& reading) {
    return HudWeaponLimitOf(reading.weapon, reading.weaponMode, reading.isScoped);
}

// TrueView re-simulates the spectated pawn at frame start and shows a weapon switch early (finding 8): its weapon,
// ground state, stance and velocity modifier come from the end of the network update instead.
bool HudCaptureSpectated(int pawnIndex, const uint8_t* pawn, float tickInterval, CEntityHandle* weapon);
void HudClearCapture();
// TrueView running the state ahead shows as the newest tick going back a few ticks (finding 22).
int HudSpectatedNewestTick();
bool HudIsStateAhead();
void HudClearStateAhead();

// m_nRoundStartCount rises when a round starts, m_totalRoundsPlayed (the fallback) when it ends: shots after a round's
// end stay in it.
struct HudRound {
    int number = -1;
    bool isWarmup = false;
    bool isFreezePeriod = false;
};
HudRound HudReadRound(uint8_t* entitySystem);

bool HudReadShownTick(uint8_t* entitySystem, int spectatedPawnIndex, const HudPawnReading& spectated,
                      float tickInterval, int* tick, bool* isOwn = nullptr);

struct HudMagazineReading {
    int32_t clip = -1;
    bool hasLastShotTime = false;
    float lastShotTime = 0.f;
};
bool HudReadMagazine(uint8_t* entitySystem, CEntityHandle weapon, HudMagazineReading* reading);
// Not burst fire, whose next attack waits for the burst's end, nor the R8, whose shot waits for its hammer.
float HudReadCycle(uint8_t* entitySystem, CEntityHandle weapon, float lastShotTime, float tickInterval);

HudStateSample HudReadStateSample(uint8_t* entitySystem, const uint8_t* pawn, CEntityHandle weapon, float tickInterval,
                                  bool isSpeedTrusted, HudGameTick* game = NULL);

constexpr uint64_t kHudMovementButtons = kHudInForward | kHudInBack | kHudInMoveLeft | kHudInMoveRight;
uint64_t HudMovementTicks(int playerSlot, int from, int to);
void HudReadFireTicks(int playerSlot, int to, HudShotUpdate* update);

void HudLogRawVelocityOnce(const uint8_t* pawn, float deltaSpeed);
void HudGameReadOnDemoStop();
