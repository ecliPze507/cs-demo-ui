#pragma once

#include <cstdint>
#include <cstring>
#include <string>

#include "entity2/entityidentity.h"
#include "hud_csv_rows.h"
#include "hud_fields.h"
#include "hud_game_shot.h"
#include "hud_shots.h"
#include "hud_weapon.h"
#include "memory.h"
#include "schema.h"

// Reading CS2's entities for the HUD, by the schema's field offsets (schema.h), every read checked first. Game thread.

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

// What the HUD can read this session (hud_fields.h), worked out and logged on the first call after the schema has been
// looked up.
const HudFieldStatus& HudReadFieldStatus();

// The pawn of a player controller: its own, else the observer pawn.
CEntityIdentity* HudFindPawn(uint8_t* entitySystem, const CEntityIdentity* controller);

// An engine message (CNetMessage::AsProto) as its protobuf bytes, through the object's own virtuals: the plugin has no
// generated class for FireBullets (hud_fire_bullets.h reads the wire format itself). False when there's none.
bool HudEngineMessageBytes(const void* engineMessage, std::string* bytes);

bool HudReadActiveWeaponHandle(const uint8_t* pawn, CEntityHandle* handle);
// m_bIsScoped: 1, 0, -1 unknown.
int HudReadIsScoped(const uint8_t* pawn);
// A weapon's m_weaponMode: 0 or 1, -1 unknown.
int HudReadWeaponMode(const uint8_t* weapon);

// Everything read from one player's pawn and active weapon.
struct HudPawnReading {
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

// The controller's pawn and its active weapon. For the spectated pawn, the weapon, ground state, stance and velocity
// modifier are the last network update's (HudCaptureSpectated). False without a pawn or its position.
bool HudReadPawn(uint8_t* entitySystem, const CEntityIdentity* controller, HudPawnReading* reading);
// The controller's pawn as it is now, with no field taken from the network update (HudCaptureSpectated): for
// hud-drawn.csv (HudDrawnRow), read as the frame is about to be drawn. Fills the row's pawn, alive and the "about to be
// drawn" fields but the ticks. False without a pawn.
bool HudReadDrawn(uint8_t* entitySystem, const CEntityIdentity* controller, HudDrawnRow* row);
// One weapon entity's definition, mode and accuracy penalty, into reading.
void HudReadWeaponAt(uint8_t* entitySystem, CEntityHandle weaponHandle, HudPawnReading* reading);
inline HudWeaponLimit HudLimitOf(const HudPawnReading& reading) {
    return HudWeaponLimitOf(reading.weapon, reading.weaponMode, reading.isScoped);
}

// TrueView re-simulates the spectated pawn from its user commands at the start of each frame, and a weapon switch can
// show there several ticks before the demo has it (up to 8 on some FACEIT demos). The frame's network update then puts
// the demo's weapon back. Read at frame start, the panel would flick to the next weapon for a frame, so the active
// weapon comes from the end of the latest network update instead (HudOnNetworkUpdate), kept for frames without one.
// There it matched the reference on every tick (docs/validation.md, finding 8). The ground state, the stance and the
// velocity modifier (TrueView had it a tick early or late on 1% of ticks, hud_hits.h) are taken there too.
// The spectated pawn at a network update: what HudReadPawn takes for it, and its newest simulation tick (below).
// False without its active weapon.
bool HudCaptureSpectated(int pawnIndex, const uint8_t* pawn, float tickInterval, CEntityHandle* weapon);
// None kept: no demo, or no pawn.
void HudClearCapture();
// The spectated player's newest simulation tick at the network updates, -1 none, and whether TrueView runs their state
// ahead of the tick on screen: their newest tick went back a few ticks lately. While it does, their ground state comes
// from their vertical speed (hud_state.cpp), and the reading before a shot doesn't settle its tick (finding 22).
int HudSpectatedNewestTick();
bool HudIsStateAhead();
// A seek: the ticks before it don't count.
void HudClearStateAhead();

// The game's round counter for the first-shot tally: m_nRoundStartCount goes up when a round starts, so a round's
// shots after its end (the few seconds before the next) stay in it. m_totalRoundsPlayed, which goes up when a round
// ends, is the fallback. number -1 while unknown.
struct HudRound {
    int number = -1;
    bool isWarmup = false;
    bool isFreezePeriod = false;
};
HudRound HudReadRound(uint8_t* entitySystem);

// The server tick of the snapshot on screen: the latest simulation time among the players TrueView doesn't
// re-simulate, alive and not SourceTV, the spectated pawn left out (a bot has no Steam ID to tell it by). The
// spectated player's own runs up to 3 ticks ahead when TrueView predicts it (M4), so it's only the fallback, for when
// nobody else is alive (isOwn says it was taken; a default reading has none). The frame and the network update both
// take it (finding 50); the rule is HudShownTickOf (hud_ticks.h). In the same numbering as
// CMsgServerUserCmd.server_tick_executed.
bool HudReadShownTick(uint8_t* entitySystem, int spectatedPawnIndex, const HudPawnReading& spectated,
                      float tickInterval, int* tick, bool* isOwn = nullptr);

// One weapon entity's magazine and last shot time (hud_shots.h), found by the handle's entry index.
struct HudMagazineReading {
    int32_t clip = -1;
    bool hasLastShotTime = false;
    float lastShotTime = 0.f;
};
bool HudReadMagazine(uint8_t* entitySystem, CEntityHandle weapon, HudMagazineReading* reading);
// The weapon's cycle at this update (HudShotCycle), -1 unknown. Not for burst fire (FAMAS, Glock), whose next attack
// waits for the burst's end while its shots come closer, nor the R8, whose shot waits for its hammer.
float HudReadCycle(uint8_t* entitySystem, CEntityHandle weapon, float lastShotTime, float tickInterval);

// A pawn's state at this network update (G15): the tick of its simulation time, its networked speed, ground state
// and its active weapon's limit. Invalid when the demo's networked speed isn't trusted (old demos): those shots keep
// the frame's tick. game: what the shot rules read of the same tick (hud_game_shot.h), when asked for: the weapon held
// and its mode, its accuracy penalty, the aim punch.
HudStateSample HudReadStateSample(uint8_t* entitySystem, const uint8_t* pawn, CEntityHandle weapon, float tickInterval,
                                  bool isSpeedTrusted, HudGameTick* game = NULL);

// W, S, A, D.
constexpr uint64_t kHudMovementButtons = 0x8 | 0x10 | 0x200 | 0x400;
// Bit i: a movement key was held, or may have been, on tick from + 1 + i (in the user commands' numbering, the same
// as the simulation time's).
uint64_t HudMovementTicks(int playerSlot, int from, int to);
// Fire held on the 64 ticks up to `to`, for placing shots (HudShotUpdate).
void HudReadFireTicks(int playerSlot, int to, HudShotUpdate* update);

// Test T1: the raw bytes of both velocity fields and the network origin, logged once per demo while the target moves.
void HudLogRawVelocityOnce(const uint8_t* pawn, float deltaSpeed);
// A demo stopped: what was found or logged for it goes.
void HudGameReadOnDemoStop();
