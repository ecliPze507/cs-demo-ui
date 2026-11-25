// The counter-strafe panel in CS:GO: reads the spectated player from the game each tick, publishes the panel's frame
// and draws it with ImGui on Direct3D 9. The panel itself is plugin/cs2-server-plugin's hud_panel.cpp.
#include "hud_csgo.h"

#include <d3d9.h>
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <mutex>
#include <utility>
#include <vector>

#include "backends/imgui_impl_dx9.h"
#include "backends/imgui_impl_win32.h"
#include "cdll_int.h"
#include "client_class.h"
#include "convar.h"
#include "dt_recv.h"
#include "edict.h"
#include "game/server/iplayerinfo.h"
#include "hud_fonts.h"
#include "hud_game_shot.h"
#include "hud_hits.h"
#include "hud_input_bits.h"
#include "hud_panel.h"
#include "hud_panel_frame.h"
#include "hud_settings.h"
#include "hud_shots.h"
#include "hud_weapon.h"
#include "icliententity.h"
#include "icliententitylist.h"
#include "igameevents.h"
#include "imgui.h"

extern IVEngineClient14* engine;
extern IClientEntityList* clientEntityList;
extern IPlayerInfoManager* playerInfoManager;

// Named, not anonymous: LTCG orders this file's globals by name, and an anonymous namespace's names carry a hash of
// the build folder.
namespace hud_csgo {

// Vtable slots of the final CS:GO build. hl2sdk's headers are a slot or more off for IBaseClientDLL.
constexpr int kGetAllClassesIndex = 8;
constexpr int kGetLocalPlayerIndex = 12;
constexpr int kWorldToScreenMatrixIndex = 37;
constexpr int kGetPlayerForUserIdIndex = 9;
constexpr int kResetIndex = 16;
constexpr int kPresentIndex = 17;
constexpr int kEndSceneIndex = 42;

constexpr int kMaxPlayers = 64;
constexpr int kSnapshotStepsKept = 4;
constexpr int kLifeAlive = 0;
constexpr int kEntityIndexMask = 0xFFF;
constexpr int kFlagOnGround = 1;
constexpr int kFlagDucking = 2;
// hl2sdk's IClientNetworkable::IsDormant() returns garbage on the final build; this byte is the game's own flag.
constexpr int kDormantOffset = 0xED;
// CS:GO's IN_SPEED; the other movement bits equal CS2's.
constexpr int kCsgoInSpeed = 1 << 17;
constexpr uint64_t kSharedButtons = kHudInAttack | kHudInJump | kHudInDuck | kHudInForward | kHudInBack |
                                    kHudInMoveLeft | kHudInMoveRight | kHudInAttack2;
// Knives beyond the two default ones have item definition indices from 500.
constexpr int kFirstSkinKnife = 500;

// The camera is at the player's drawn eyes, which trail the networked position by the interpolation delay:
// 8 units at 250 u/s. Allowed: a base plus what the player covers in kInEyeLagSeconds.
constexpr float kInEyeBaseDistance = 12.0f;
constexpr float kInEyeLagSeconds = 0.12f;
constexpr float kInEyeMaxDistance = 72.0f;
// Eye heights: 46 crouched, 64 standing, 32 while planting the bomb (seen in game). The drawn height glides between
// them while the networked one jumps, so the camera only has to be within this range above the feet.
constexpr float kInEyeMinHeight = 20.0f;
constexpr float kInEyeMaxHeight = 74.0f;
// The player already followed keeps the camera within kInEyeMaxDistance and this much more height: as they slow down,
// the drawn eyes still trail by the distance from the faster ticks before (lost 59 times in one FACEIT run).
constexpr float kInEyeKeptHeight = 16.0f;

// Right edge, between the kill feed and the spectator HUD's player list (CS2's default of 0.5 is on top of the list).
constexpr float kPanelFractionX = 0.98f;
constexpr float kPanelFractionY = 0.39f;
constexpr float kPanelOpacity = 160.f / 255.f;

std::mutex logMutex;

void HudLog(const char* format, ...) {
    char line[1024];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    std::lock_guard<std::mutex> lock(logMutex);
    FILE* file = nullptr;
    if (fopen_s(&file, "hud_csgo.log", "a") == 0 && file != nullptr) {
        fprintf(file, "%s\n", line);
        fclose(file);
    }
}

struct Offsets {
    int velocity = -1;
    int lifeState = -1;
    int flags = -1;
    int origin = -1;
    int viewOffsetZ = -1;
    int oldButtons = -1;
    int isScoped = -1;
    int velocityModifier = -1;
    int activeWeapon = -1;
    int itemDefinitionIndex = -1;
    int weaponMode = -1;
    int clip = -1;
    int lastShotTime = -1;
    int accuracyPenalty = -1;
    int recoilIndex = -1;
    int team = -1;
    int weaponOwner = -1;

    bool HasPlayer() const { return velocity >= 0 && lifeState >= 0 && origin >= 0 && viewOffsetZ >= 0; }
};

Offsets offsets;
bool areOffsetsTried = false;

int FindOffset(RecvTable* table, const char* name, int base, int depth) {
    if (table == nullptr || depth > 8) {
        return -1;
    }
    for (int i = 0; i < table->m_nProps; i++) {
        RecvProp* prop = &table->m_pProps[i];
        if (prop->GetName() != nullptr && strcmp(prop->GetName(), name) == 0) {
            return base + prop->GetOffset();
        }
        if (prop->GetDataTable() != nullptr) {
            int found = FindOffset(prop->GetDataTable(), name, base + prop->GetOffset(), depth + 1);
            if (found >= 0) {
                return found;
            }
        }
    }
    return -1;
}

RecvProp* FindProp(RecvTable* table, const char* name, int depth) {
    if (table == nullptr || depth > 8) {
        return nullptr;
    }
    for (int i = 0; i < table->m_nProps; i++) {
        RecvProp* prop = &table->m_pProps[i];
        if (prop->GetName() != nullptr && strcmp(prop->GetName(), name) == 0) {
            return prop;
        }
        if (RecvProp* found = FindProp(prop->GetDataTable(), name, depth + 1)) {
            return found;
        }
    }
    return nullptr;
}

// The velocity as received. The game rewrites the player's own field after some updates, most of a tick back toward
// the tick before; the demo parser and the shot report read what arrived.
RecvVarProxyFn originalVelocityProxy[2] = {};
float receivedVelocity[kMaxPlayers + 1][2] = {};
bool hasReceivedVelocity[kMaxPlayers + 1] = {};

template <int axis>
void VelocityProxy(const CRecvProxyData* data, void* object, void* out) {
    int index = data->m_ObjectID;
    if (index > 0 && index <= kMaxPlayers) {
        receivedVelocity[index][axis] = data->m_Value.m_Float;
        hasReceivedVelocity[index] = true;
    }
    originalVelocityProxy[axis](data, object, out);
}

void HookVelocity(RecvTable* player) {
    RecvProp* props[2] = {FindProp(player, "m_vecVelocity[0]", 0), FindProp(player, "m_vecVelocity[1]", 0)};
    if (props[0] == nullptr || props[1] == nullptr || props[0]->GetProxyFn() == nullptr ||
        props[1]->GetProxyFn() == nullptr) {
        HudLog("velocity not hooked: the field is read");
        return;
    }
    originalVelocityProxy[0] = props[0]->GetProxyFn();
    originalVelocityProxy[1] = props[1]->GetProxyFn();
    props[0]->SetProxyFn(&VelocityProxy<0>);
    props[1]->SetProxyFn(&VelocityProxy<1>);
    HudLog("velocity hooked");
}

// Demos before network protocol 13846 or so don't carry m_nOldButtons: the client's field stays 0. Keys are shown
// once the demo has sent the field for anyone; a full update sends every field.
RecvVarProxyFn originalButtonsProxy = nullptr;
bool hasDemoButtons = false;

void ButtonsProxy(const CRecvProxyData* data, void* object, void* out) {
    hasDemoButtons = true;
    originalButtonsProxy(data, object, out);
}

void HookButtons(RecvTable* player) {
    RecvProp* prop = FindProp(player, "m_nOldButtons", 0);
    if (prop == nullptr || prop->GetProxyFn() == nullptr) {
        HudLog("buttons not hooked: keys shown as read");
        hasDemoButtons = true;
        return;
    }
    originalButtonsProxy = prop->GetProxyFn();
    prop->SetProxyFn(&ButtonsProxy);
}

// Offsets come from the client's receive tables: nothing is tied to a build.
void FindOffsets(void* clientDll) {
    areOffsetsTried = true;
    typedef ClientClass*(__thiscall * GetAllClassesFn)(void*);
    auto getAllClasses = (GetAllClassesFn)(*(void***)clientDll)[kGetAllClassesIndex];
    int classes = 0;
    for (ClientClass* c = getAllClasses(clientDll); c != nullptr && classes < 2000; c = c->m_pNext, classes++) {
        if (c->m_pNetworkName == nullptr) {
            continue;
        }
        RecvTable* table = c->m_pRecvTable;
        if (strcmp(c->m_pNetworkName, "CCSPlayer") == 0) {
            offsets.velocity = FindOffset(table, "m_vecVelocity[0]", 0, 0);
            offsets.lifeState = FindOffset(table, "m_lifeState", 0, 0);
            offsets.flags = FindOffset(table, "m_fFlags", 0, 0);
            offsets.origin = FindOffset(table, "m_vecOrigin", 0, 0);
            offsets.viewOffsetZ = FindOffset(table, "m_vecViewOffset[2]", 0, 0);
            offsets.oldButtons = FindOffset(table, "m_nOldButtons", 0, 0);
            offsets.isScoped = FindOffset(table, "m_bIsScoped", 0, 0);
            offsets.velocityModifier = FindOffset(table, "m_flVelocityModifier", 0, 0);
            offsets.activeWeapon = FindOffset(table, "m_hActiveWeapon", 0, 0);
            offsets.team = FindOffset(table, "m_iTeamNum", 0, 0);
            HookVelocity(table);
            HookButtons(table);
        } else if (strcmp(c->m_pNetworkName, "CWeaponCSBase") == 0) {
            offsets.itemDefinitionIndex = FindOffset(table, "m_iItemDefinitionIndex", 0, 0);
            offsets.weaponMode = FindOffset(table, "m_weaponMode", 0, 0);
            offsets.clip = FindOffset(table, "m_iClip1", 0, 0);
            offsets.lastShotTime = FindOffset(table, "m_fLastShotTime", 0, 0);
            offsets.accuracyPenalty = FindOffset(table, "m_fAccuracyPenalty", 0, 0);
            offsets.recoilIndex = FindOffset(table, "m_flRecoilIndex", 0, 0);
            offsets.weaponOwner = FindOffset(table, "m_hOwnerEntity", 0, 0);
            HudLog("weapon offsets: clip 0x%X lastShotTime 0x%X accuracyPenalty 0x%X recoilIndex 0x%X owner 0x%X",
                   offsets.clip, offsets.lastShotTime, offsets.accuracyPenalty, offsets.recoilIndex,
                   offsets.weaponOwner);
        }
    }
    HudLog(
        "offsets from %d classes: velocity 0x%X lifeState 0x%X flags 0x%X origin 0x%X viewOffsetZ 0x%X "
        "oldButtons 0x%X isScoped 0x%X velocityModifier 0x%X activeWeapon 0x%X itemDefinitionIndex 0x%X "
        "weaponMode 0x%X",
        classes, offsets.velocity, offsets.lifeState, offsets.flags, offsets.origin, offsets.viewOffsetZ,
        offsets.oldButtons, offsets.isScoped, offsets.velocityModifier, offsets.activeWeapon,
        offsets.itemDefinitionIndex, offsets.weaponMode);
}

template <typename T>
T Field(void* entity, int offset) {
    T value;
    memcpy(&value, (char*)entity + offset, sizeof(T));
    return value;
}

void* EntityAt(int index) {
    IClientEntity* entity = clientEntityList->GetClientEntity(index);
    void* base = entity != nullptr ? entity->GetBaseEntity() : nullptr;
    if (base == nullptr || Field<unsigned char>(base, kDormantOffset) != 0) {
        return nullptr;
    }
    return base;
}

void* LivingPlayer(int slot) {
    void* player = EntityAt(slot);
    if (player == nullptr || Field<unsigned char>(player, offsets.lifeState) != kLifeAlive) {
        return nullptr;
    }
    return player;
}

// The camera's position is where the view-projection matrix's x, y and w rows all give zero.
bool CameraOrigin(float out[3]) {
    typedef const float*(__thiscall * WorldToScreenMatrixFn)(void*);
    const float* m = ((WorldToScreenMatrixFn)(*(void***)engine)[kWorldToScreenMatrixIndex])(engine);
    if (m == nullptr) {
        return false;
    }
    const float* a = m;
    const float* b = m + 4;
    const float* c = m + 12;
    float det =
        a[0] * (b[1] * c[2] - b[2] * c[1]) - a[1] * (b[0] * c[2] - b[2] * c[0]) + a[2] * (b[0] * c[1] - b[1] * c[0]);
    if (fabsf(det) < 1e-12f) {
        return false;
    }
    float r[3] = {-a[3], -b[3], -c[3]};
    out[0] =
        (r[0] * (b[1] * c[2] - b[2] * c[1]) - a[1] * (r[1] * c[2] - b[2] * r[2]) + a[2] * (r[1] * c[1] - b[1] * r[2])) /
        det;
    out[1] =
        (a[0] * (r[1] * c[2] - b[2] * r[2]) - r[0] * (b[0] * c[2] - b[2] * c[0]) + a[2] * (b[0] * r[2] - r[1] * c[0])) /
        det;
    out[2] =
        (a[0] * (b[1] * r[2] - r[1] * c[1]) - a[1] * (b[0] * r[2] - r[1] * c[0]) + r[0] * (b[0] * c[1] - b[1] * c[0])) /
        det;
    return true;
}

// In a GOTV demo the local player has no observer target: the spectated player is the living one whose eyes the
// camera sits in. 0 with the free or chase camera.
int spectatedSlot = 0;

// The fastest vertical speed of each player within the last kInEyeLagSeconds: on landing the networked feet stop at
// once while the drawn eyes are still coming down.
float recentVertical[kMaxPlayers + 1] = {};
int recentVerticalTick[kMaxPlayers + 1] = {};

float TickInterval();

float RecentVertical(int slot, float vz, int tick) {
    int window = (int)(kInEyeLagSeconds / HudTickIntervalOrDefault(TickInterval()) + 0.5f);
    int age = tick - recentVerticalTick[slot];
    if (fabsf(vz) >= recentVertical[slot] || age < 0 || age > window) {
        recentVertical[slot] = fabsf(vz);
        recentVerticalTick[slot] = tick;
    }
    return recentVertical[slot];
}

void FindSpectated() {
    int kept = spectatedSlot;
    spectatedSlot = 0;
    float camera[3];
    if (!offsets.HasPlayer() || !CameraOrigin(camera)) {
        return;
    }
    int tick = engine->GetDemoPlaybackTick();
    float best = 1e9f;
    for (int i = 1; i <= kMaxPlayers; i++) {
        void* player = LivingPlayer(i);
        if (player == nullptr) {
            continue;
        }
        float dx = Field<float>(player, offsets.origin) - camera[0];
        float dy = Field<float>(player, offsets.origin + 4) - camera[1];
        float height = camera[2] - Field<float>(player, offsets.origin + 8);
        float vz = RecentVertical(i, Field<float>(player, offsets.velocity + 8), tick);
        // In the air the feet trail too.
        float slack = kInEyeLagSeconds * vz + (i == kept ? kInEyeKeptHeight : 0.f);
        if (height < kInEyeMinHeight - slack || height > kInEyeMaxHeight + slack) {
            continue;
        }
        float vx = Field<float>(player, offsets.velocity);
        float vy = Field<float>(player, offsets.velocity + 4);
        float allowed = kInEyeBaseDistance + kInEyeLagSeconds * sqrtf(vx * vx + vy * vy);
        if (i == kept || allowed > kInEyeMaxDistance) {
            allowed = kInEyeMaxDistance;
        }
        float distance = sqrtf(dx * dx + dy * dy);
        if (distance < allowed && distance < best) {
            best = distance;
            spectatedSlot = i;
        }
    }
}

float TickInterval() {
    CGlobalVars* globals = playerInfoManager != nullptr ? playerInfoManager->GetGlobalVars() : nullptr;
    float interval = globals != nullptr ? globals->interval_per_tick : 0.f;
    return interval > 0.001f && interval < 0.1f ? interval : 0.f;
}

// Set by the test script's "hud_shot NAME" or after a shot in a test run; Draw saves the next frame.
char pendingShot[64] = {};

HudPanelFrame& panelFrame = *new HudPanelFrame();
int shownTick = -1;
int shownSlot = 0;
FILE* csv = nullptr;
FILE* shotsCsv = nullptr;
FILE* timingCsv = nullptr;
int timedTick = -1;
constexpr int kMaxAutoShots = 60;
int shotAtTick = -1;
int lastAutoShot = -100000;
int autoShots = 0;
const char* shotWhy = "";

// A tick as read. Its shots are judged when the next tick is read: the tick's packet can bring weapon_fire after the
// network update's end. A shot is judged by the tick before (hud_shots.h, HudShotLimit).
struct TickRecord {
    int tick = -1;
    float speed = 0.f;
    HudWeaponLimit limit;
    HudRecoveryInput recovery;
    int isOnGround = -1;
    bool isHit = false;
    int clip = -1;
    int detectedShots = 0;
    bool isWeaponLive = true;
    bool hasPenalty = false;
    float penalty = 0.f;
    bool hasRecoilIndex = false;
    float recoilIndex = 0.f;
};

HudShotDetector& shotDetector = *new HudShotDetector();
HudShotTracker& shotTracker = *new HudShotTracker();
HudHitDetector& hitDetector = *new HudHitDetector();
TickRecord pendingTick;
TickRecord judgedTick;

void ClearPanel() {
    panelFrame.hasPlayer = false;
    panelFrame.history.Clear();
    panelFrame.shots.Clear();
    shotTracker.Clear();
    shotDetector.Reset();
    hitDetector.Reset();
    pendingTick = TickRecord();
    judgedTick = TickRecord();
    shotAtTick = -1;
    shownTick = -1;
    shownSlot = 0;
}

// Shots and hits from the demo's game events. A gun picked up from the ground keeps no owner in a GOTV demo, and its
// magazine, last shot time and penalty stay as they were: only weapon_fire shows its shots.
struct ShotEvent {
    int tick;
    int slot;
    int isGun;  // by the event's weapon name, -1 for a name the table lacks
};
struct HurtEvent {
    int tick;
    int attacker;
    bool isEnemy;
};
std::vector<ShotEvent>& shotEvents = *new std::vector<ShotEvent>();
std::vector<HurtEvent>& hurtEvents = *new std::vector<HurtEvent>();
bool hasGameEvents = false;
int loggedEvents = 0;

// The SDK header leaves this slot unnamed.
int PlayerForUserId(int userId) {
    typedef int(__thiscall * GetPlayerForUserIdFn)(void*, int);
    return ((GetPlayerForUserIdFn)(*(void***)engine)[kGetPlayerForUserIdIndex])(engine, userId);
}

int TeamOf(int slot) {
    void* player = slot > 0 && slot <= kMaxPlayers && offsets.team >= 0 ? EntityAt(slot) : nullptr;
    return player != nullptr ? Field<int>(player, offsets.team) : 0;
}

int IsGunName(const char* weapon) {
    char name[64];
    snprintf(name, sizeof(name), strncmp(weapon, "weapon_", 7) == 0 ? "%s" : "weapon_%s", weapon);
    const HudWeaponSpeed* found = FindHudWeaponByClassName(name);
    return found == nullptr ? -1 : HudWeaponShowsThreshold(found->category) ? 1 : 0;
}

class EventListener : public IGameEventListener2 {
   public:
    void FireGameEvent(IGameEvent* event) override {
        if (event == nullptr || !engine->IsPlayingDemo()) {
            return;
        }
        int tick = engine->GetDemoPlaybackTick();
        const char* name = event->GetName();
        if (strcmp(name, "weapon_fire") == 0) {
            const char* weapon = event->GetString("weapon");
            int slot = PlayerForUserId(event->GetInt("userid"));
            shotEvents.push_back({tick, slot, IsGunName(weapon)});
            if (loggedEvents < 5) {
                loggedEvents++;
                HudLog("weapon_fire tick %d slot %d %s, gun %d", tick, slot, weapon, IsGunName(weapon));
            }
        } else if (strcmp(name, "player_hurt") == 0) {
            // As CS2's history file: a gun's damage that took health. A grenade on the shot's tick is no hit.
            if (IsGunName(event->GetString("weapon")) != 1 || event->GetInt("dmg_health") <= 0) {
                return;
            }
            int attacker = PlayerForUserId(event->GetInt("attacker"));
            int victim = PlayerForUserId(event->GetInt("userid"));
            int attackerTeam = TeamOf(attacker);
            int victimTeam = TeamOf(victim);
            hurtEvents.push_back({tick, attacker, attackerTeam != 0 && victimTeam != 0 && attackerTeam != victimTeam});
        }
    }
    int GetEventDebugID() override { return EVENT_DEBUG_ID_INIT; }
};
EventListener& eventListener = *new EventListener();

void PruneEvents(int tick) {
    auto isOld = [tick](int at) { return at < tick - kHudMaxTickJump || at > tick + kHudMaxTickJump; };
    shotEvents.erase(
        std::remove_if(shotEvents.begin(), shotEvents.end(), [&](const ShotEvent& e) { return isOld(e.tick); }),
        shotEvents.end());
    hurtEvents.erase(
        std::remove_if(hurtEvents.begin(), hurtEvents.end(), [&](const HurtEvent& e) { return isOld(e.tick); }),
        hurtEvents.end());
}

int EventShots(const TickRecord& record) {
    const HudWeaponSpeed* held =
        record.recovery.heldItemDef != 0 ? FindHudWeapon(record.recovery.heldItemDef) : nullptr;
    bool isHeldGun = held != nullptr && HudWeaponShowsThreshold(held->category);
    int shots = 0;
    for (const ShotEvent& e : shotEvents) {
        if (e.tick == record.tick && e.slot == shownSlot && (e.isGun == 1 || (e.isGun < 0 && isHeldGun))) {
            shots++;
        }
    }
    return shots;
}

int HitsEnemy(int tick) {
    for (const HurtEvent& e : hurtEvents) {
        if (e.tick == tick && e.attacker == shownSlot && e.isEnemy) {
            return 1;
        }
    }
    return 0;
}

struct WeaponReading {
    const HudWeaponSpeed* weapon = nullptr;
    const char* className = nullptr;
    uint32_t handle = 0;
    int itemDefinitionIndex = -1;
    int weaponMode = -1;
    int clip = -1;
    bool hasLastShotTime = false;
    float lastShotTime = 0.f;
    bool hasPenalty = false;
    float penalty = 0.f;
    bool hasRecoilIndex = false;
    float recoilIndex = 0.f;
    int ownerSlot = -1;
};

WeaponReading ReadWeapon(void* player) {
    WeaponReading reading;
    if (offsets.activeWeapon < 0 || offsets.itemDefinitionIndex < 0) {
        return reading;
    }
    reading.handle = (uint32_t)Field<int>(player, offsets.activeWeapon);
    void* weapon = EntityAt((int)(reading.handle & kEntityIndexMask));
    if (weapon == nullptr) {
        return reading;
    }
    reading.itemDefinitionIndex = Field<short>(weapon, offsets.itemDefinitionIndex);
    if (offsets.weaponMode >= 0) {
        reading.weaponMode = Field<int>(weapon, offsets.weaponMode);
    }
    if (offsets.clip >= 0) {
        reading.clip = Field<int>(weapon, offsets.clip);
    }
    if (offsets.lastShotTime >= 0) {
        reading.hasLastShotTime = true;
        reading.lastShotTime = Field<float>(weapon, offsets.lastShotTime);
    }
    if (offsets.accuracyPenalty >= 0) {
        reading.hasPenalty = true;
        reading.penalty = Field<float>(weapon, offsets.accuracyPenalty);
    }
    if (offsets.recoilIndex >= 0) {
        reading.hasRecoilIndex = true;
        reading.recoilIndex = Field<float>(weapon, offsets.recoilIndex);
    }
    if (offsets.weaponOwner >= 0) {
        reading.ownerSlot = Field<int>(weapon, offsets.weaponOwner) & kEntityIndexMask;
    }
    reading.weapon = reading.itemDefinitionIndex > 0 ? FindHudWeapon((uint16_t)reading.itemDefinitionIndex) : nullptr;
    if (reading.weapon != nullptr) {
        reading.className = reading.weapon->className;
    } else if (reading.itemDefinitionIndex >= kFirstSkinKnife) {
        reading.className = "weapon_knife";
    }
    return reading;
}

void SpectatedName(char* out, size_t size) {
    // player_info_t's size differs between SDK and game builds: room to spare.
    union {
        player_info_t info;
        char room[1024];
    } buffer;
    memset(&buffer, 0, sizeof(buffer));
    engine->GetPlayerInfo(spectatedSlot, &buffer.info);
    snprintf(out, size, "%s", buffer.info.name);
}

// GOTV records a snapshot every tick or every other tick (tv_snapshotrate 64 on a 128-tick server, as FACEIT's demos):
// the commonest step between updates of one player, so a step that long is no gap.
int stepCounts[kSnapshotStepsKept + 1] = {};
int stepsCounted = 0;
bool wasPlayingDemo = false;

int SnapshotTicks() {
    int best = 1;
    for (int step = 2; step <= kSnapshotStepsKept; step++) {
        if (stepCounts[step] > stepCounts[best]) {
            best = step;
        }
    }
    return best;
}

void CountStep(int step) {
    if (step < 1 || step > kSnapshotStepsKept) {
        return;
    }
    stepCounts[step]++;
    if (++stepsCounted >= 512) {  // older demos weigh less
        for (int& count : stepCounts) {
            count /= 2;
        }
        stepsCounted = 0;
    }
}

// Judges a tick's shots once its packet is read in full: by the magazine without game events, else by weapon_fire.
void JudgeTick(const TickRecord& t, const TickRecord& before) {
    bool isBeforeRecent = before.tick >= 0 && t.tick > before.tick && t.tick - before.tick <= kHudMaxShotUpdateTicks;
    HudShotLimit tickLimit = {t.limit.showsThreshold, t.limit.threshold, false};
    HudShotLimit beforeLimit = {before.limit.showsThreshold, before.limit.threshold, false};
    HudShotLimit shotLimit = isBeforeRecent ? beforeLimit : tickLimit;
    HudRecoveryInput shotRecovery = HudShotRecovery(isBeforeRecent ? &before.recovery : nullptr, t.recovery);

    int shots = hasGameEvents ? EventShots(t) : t.detectedShots;
    // As the shot report: a weapon_fire on an empty magazine that stays empty is a dry fire.
    if (hasGameEvents && isBeforeRecent && t.clip == 0 && before.clip == 0) {
        shots = 0;
    }
    HudShotGame game;
    bool hasGame = shots > 0 && shotLimit.hasThreshold;
    if (hasGame) {
        HudShotFacts facts;
        facts.weapon = shotRecovery.itemDef != 0 ? FindHudWeapon(shotRecovery.itemDef) : nullptr;
        facts.modeIndex = isBeforeRecent ? before.limit.modeIndex : t.limit.modeIndex;
        facts.isOnGround = t.isOnGround;
        facts.wasOnGround = isBeforeRecent ? before.isOnGround : -1;
        facts.isCrouched = t.recovery.isCrouched;
        facts.hasPenaltyBefore = isBeforeRecent && before.hasPenalty;
        facts.penaltyBefore = before.penalty;
        facts.hasRecoilIndexBefore = isBeforeRecent && before.hasRecoilIndex;
        facts.recoilIndexBefore = before.recoilIndex;
        game = HudJudgeShot(facts, panelFrame.tickInterval);
        game.hitsEnemy = hasGameEvents ? HitsEnemy(t.tick) : -1;
    }
    shotTracker.SetTickInterval(panelFrame.tickInterval);
    shotTracker.SetSnapshotTicks(SnapshotTicks());
    shotTracker.Update(t.tick, t.speed, t.limit.threshold, t.limit.showsThreshold, t.isOnGround, shots, shotLimit,
                       t.isHit, shotRecovery, hasGame ? &game : nullptr);

    char name[64] = "";
    if (shotsCsv != nullptr) {
        SpectatedName(name, sizeof(name));
    }
    if (shotsCsv != nullptr && hasGame) {
        const HudJudgedShot& added = shotTracker.LastAdded();
        const HudShotSummary& burst = shotTracker.Summary();
        const HudWeaponSpeed* gun = shotRecovery.itemDef != 0 ? FindHudWeapon(shotRecovery.itemDef) : nullptr;
        fprintf(shotsCsv, "%d,%s,%s,%d,%s,%.4f,%.2f,%d,%d,%s,%.6f,%d,%d,%d\n", t.tick, name,
                gun != nullptr ? gun->className : "", shots, HudShotVerdictName(added.verdict), t.speed,
                burst.threshold, burst.burstShots, t.isOnGround, HudFreshCauseName(added.freshCause), before.penalty,
                game.hitsEnemy, before.isWeaponLive, t.detectedShots);
        fflush(shotsCsv);
    }
    // A burst's timing, once known.
    const HudShotSummary& burst = shotTracker.Summary();
    bool isTimed = HudIsTimingBefore(burst.verdict) || burst.ticksUntilAccurate != kHudTimingPending;
    bool isTimingNew = timingCsv != nullptr && burst.hasShot && burst.tick != timedTick && isTimed;
    if (isTimingNew) {
        timedTick = burst.tick;
        fprintf(timingCsv, "%d,%s,%s,%d,%d,%d\n", burst.tick, name, HudShotVerdictName(burst.verdict),
                burst.ticksAccurateBefore, burst.ticksUntilAccurate, burst.isStopFromHit);
        fflush(timingCsv);
    }

    // Test runs: a screenshot once a burst's timing is known or after a hit, at most one a second.
    int ticksPerSecond = (int)(1.f / panelFrame.tickInterval);
    if (shotAtTick >= 0 && t.tick > shotAtTick + ticksPerSecond / 2) {
        shotAtTick = -1;  // a seek went past it
    }
    if ((isTimingNew || (timingCsv != nullptr && t.isHit)) && shotAtTick < 0 && autoShots < kMaxAutoShots &&
        t.tick - lastAutoShot > ticksPerSecond) {
        shotAtTick = t.tick + (t.isHit ? ticksPerSecond / 4 : ticksPerSecond / 10);
        shotWhy = t.isHit ? "hit" : "timing";
    }
    if (shotAtTick >= 0 && t.tick >= shotAtTick && pendingShot[0] == '\0') {
        snprintf(pendingShot, sizeof(pendingShot), "%s_%d", shotWhy, t.tick);
        lastAutoShot = t.tick;
        shotAtTick = -1;
        autoShots++;
    }
}

// After the tick's network update, on the game's main thread.
void ReadTick() {
    int tick = engine->GetDemoPlaybackTick();
    bool isPlayingDemo = engine->IsPlayingDemo();
    if (isPlayingDemo && !wasPlayingDemo) {  // a new demo
        hasDemoButtons = originalButtonsProxy == nullptr;
        std::fill(std::begin(stepCounts), std::end(stepCounts), 0);
        stepsCounted = 0;
    }
    wasPlayingDemo = isPlayingDemo;
    void* player = spectatedSlot != 0 && offsets.HasPlayer() ? LivingPlayer(spectatedSlot) : nullptr;
    if (!isPlayingDemo || player == nullptr) {
        if (panelFrame.hasPlayer || shownSlot != 0) {
            ClearPanel();
            HudPublishPanelFrame(panelFrame);
        }
        return;
    }
    if (spectatedSlot != shownSlot || tick < shownTick || (shownTick >= 0 && tick - shownTick > kHudMaxTickJump)) {
        ClearPanel();
        shownSlot = spectatedSlot;
    }
    if (tick == shownTick) {
        return;
    }
    if (shownTick >= 0) {
        CountStep(tick - shownTick);
    }
    bool isGap = shownTick >= 0 && tick > shownTick + SnapshotTicks();
    PruneEvents(tick);

    float fieldX = Field<float>(player, offsets.velocity);
    float fieldY = Field<float>(player, offsets.velocity + 4);
    bool isReceived = hasReceivedVelocity[spectatedSlot];
    float x = isReceived ? receivedVelocity[spectatedSlot][0] : fieldX;
    float y = isReceived ? receivedVelocity[spectatedSlot][1] : fieldY;
    int csgoButtons = offsets.oldButtons >= 0 ? Field<int>(player, offsets.oldButtons) : 0;
    int isScoped = offsets.isScoped >= 0 ? Field<unsigned char>(player, offsets.isScoped) : -1;
    WeaponReading held = ReadWeapon(player);
    int weaponMode = held.weaponMode;
    const char* className = held.className;
    HudWeaponLimit limit = HudWeaponLimitOf(held.weapon, weaponMode, isScoped);
    int flags = offsets.flags >= 0 ? Field<int>(player, offsets.flags) : -1;

    HudPanelReading reading;
    reading.tick = tick;
    reading.speed = sqrtf(x * x + y * y);
    reading.showsThreshold = limit.showsThreshold;
    reading.maxSpeed = limit.maxSpeed;
    reading.threshold = limit.threshold;
    reading.isScoped = isScoped == 1;
    reading.weaponClassName = className;
    reading.hasButtons = offsets.oldButtons >= 0 && hasDemoButtons;
    reading.buttons = ((uint64_t)csgoButtons & kSharedButtons) | (csgoButtons & kCsgoInSpeed ? kHudInSpeed : 0);
    reading.isOnGround = flags >= 0 ? (flags & kFlagOnGround) != 0 : -1;
    reading.velocityModifier = offsets.velocityModifier >= 0 ? Field<float>(player, offsets.velocityModifier) : 1.f;

    float interval = TickInterval();
    // CS:GO drops the modifier and the health on the damage's own tick: the impact mark goes on the cut.
    bool isHit = hitDetector.Update(tick, spectatedSlot, true, offsets.velocityModifier >= 0, reading.velocityModifier,
                                    -1, HudTickIntervalOrDefault(interval));
    reading.isHit = isHit;
    reading.hitImpactBack = 0;
    panelFrame.hasPlayer = true;
    panelFrame.tickInterval = HudTickIntervalOrDefault(interval);
    panelFrame.tickFraction = 1.f;
    HudShowReading(reading, &shownTick, &panelFrame);

    TickRecord now;
    now.tick = tick;
    now.speed = reading.speed;
    now.limit = limit;
    now.recovery.itemDef = held.weapon != nullptr ? held.weapon->itemDefinitionIndex : (uint16_t)0;
    now.recovery.weaponMode = (int8_t)HudFireMode(weaponMode);
    now.recovery.isCrouched = (int8_t)(flags >= 0 ? (flags & kFlagDucking) != 0 : -1);
    if (held.itemDefinitionIndex > 0) {
        now.recovery.heldItemDef = (uint16_t)held.itemDefinitionIndex;
        now.recovery.heldModeIndex = HudIsGameModeKnown(held.weapon, weaponMode, isScoped)
                                         ? (int8_t)HudGameModeIndex(held.weapon, limit.modeIndex)
                                         : (int8_t)-1;
    }
    now.isOnGround = reading.isOnGround;
    now.isHit = isHit;
    now.clip = held.clip;
    now.detectedShots =
        shotDetector.Update(tick, spectatedSlot, held.handle, held.clip, held.hasLastShotTime, held.lastShotTime);
    now.isWeaponLive = held.ownerSlot < 0 || held.ownerSlot == spectatedSlot;
    now.hasPenalty = held.hasPenalty && now.isWeaponLive;
    now.penalty = held.penalty;
    now.hasRecoilIndex = held.hasRecoilIndex && now.isWeaponLive;
    now.recoilIndex = held.recoilIndex;

    if (pendingTick.tick >= 0) {
        JudgeTick(pendingTick, judgedTick);
        judgedTick = pendingTick;
    }
    if (isGap) {
        shotTracker.MarkGap();
    }
    pendingTick = now;
    panelFrame.shots = shotTracker;
    HudPublishPanelFrame(panelFrame);

    if (csv != nullptr) {
        char name[64] = "";
        SpectatedName(name, sizeof(name));
        fprintf(csv, "%d,%s,%.4f,%d,%.1f,%.2f,%d,%d,%s,%d,%.4f,%.6f,%d,%.4f,%d,%d,%d,%d,%d\n", tick, name,
                reading.speed, csgoButtons, reading.maxSpeed, reading.threshold, reading.isOnGround, isScoped,
                className ? className : "", weaponMode, reading.velocityModifier, interval, isHit,
                sqrtf(fieldX * fieldX + fieldY * fieldY), isReceived, now.isWeaponLive, reading.hasButtons,
                SnapshotTicks(), isGap);
    }
}

typedef HRESULT(__stdcall* PresentFn)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
typedef HRESULT(__stdcall* ResetFn)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
typedef HRESULT(__stdcall* EndSceneFn)(IDirect3DDevice9*);
PresentFn originalPresent = nullptr;
ResetFn originalReset = nullptr;
EndSceneFn originalEndScene = nullptr;
bool areHooksTried = false;
bool isImguiReady = false;
HWND gameWindow = nullptr;

// Dragging the panel while CS:GO frees the mouse (demo player, console). The mouse is only read, never taken: every
// click still reaches the game.
struct PanelDrag {
    float fractionX = kPanelFractionX;
    float fractionY = kPanelFractionY;
    ImVec2 position;
    ImVec2 size;
    int framesOffCentre = 0;
    bool wasButtonDown = false;
    bool isDragging = false;
    ImVec2 grab;
};
PanelDrag drag;

// While the camera has the mouse, CS:GO puts the cursor back at the window's centre every frame, so between frames it
// gets only a few pixels away. Further away for a few frames in a row, the mouse is free.
constexpr float kFreeMouseDistance = 48.f;
constexpr int kFreeMouseFrames = 3;

bool CursorInWindow(ImVec2 displaySize, ImVec2* out) {
    RECT client = {};
    POINT point = {};
    if (gameWindow == nullptr || GetForegroundWindow() != gameWindow || !GetCursorPos(&point) ||
        !ScreenToClient(gameWindow, &point) || !GetClientRect(gameWindow, &client) || client.right <= 0 ||
        client.bottom <= 0) {
        return false;
    }
    float dx = (float)point.x - (float)client.right * 0.5f;
    float dy = (float)point.y - (float)client.bottom * 0.5f;
    drag.framesOffCentre = dx * dx + dy * dy > kFreeMouseDistance * kFreeMouseDistance ? drag.framesOffCentre + 1 : 0;
    out->x = (float)point.x * displaySize.x / (float)client.right;
    out->y = (float)point.y * displaySize.y / (float)client.bottom;
    return true;
}

// CS:GO hides Windows' cursor outside its own menus: an arrow shows where the mouse is over the panel.
void DrawCursor(ImVec2 at) {
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    float s = ImGui::GetFontSize();
    ImVec2 points[] = {at, ImVec2(at.x, at.y + s * 1.1f), ImVec2(at.x + s * 0.3f, at.y + s * 0.8f),
                       ImVec2(at.x + s * 0.75f, at.y + s * 0.75f)};
    draw->AddConvexPolyFilled(points, 4, IM_COL32(255, 255, 255, 255));
    draw->AddPolyline(points, 4, IM_COL32(0, 0, 0, 255), ImDrawFlags_Closed, 1.f);
}

// Returns whether the cursor is over the panel or moving it.
bool UpdateDrag(ImVec2 displaySize) {
    ImVec2 cursor;
    bool hasCursor = CursorInWindow(displaySize, &cursor);
    bool isFree = hasCursor && drag.framesOffCentre >= kFreeMouseFrames;
    bool isButtonDown = hasCursor && (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    bool isOver = isFree && drag.size.x > 0.f && cursor.x >= drag.position.x &&
                  cursor.x <= drag.position.x + drag.size.x && cursor.y >= drag.position.y &&
                  cursor.y <= drag.position.y + drag.size.y;
    if (isButtonDown && !drag.wasButtonDown && isOver) {
        drag.isDragging = true;
        drag.grab = ImVec2(cursor.x - drag.position.x, cursor.y - drag.position.y);
    }
    if (!isButtonDown && drag.isDragging) {
        drag.isDragging = false;
        HudLog("panel moved to %.3f %.3f", drag.fractionX, drag.fractionY);
    }
    drag.wasButtonDown = isButtonDown;
    if (drag.isDragging && displaySize.x > 0.f && displaySize.y > 0.f) {
        // fractionX/Y are the panel's right middle point, as on CS2.
        float x = (std::clamp)(cursor.x - drag.grab.x, 0.f, (std::max)(displaySize.x - drag.size.x, 0.f));
        float y = (std::clamp)(cursor.y - drag.grab.y, 0.f, (std::max)(displaySize.y - drag.size.y, 0.f));
        drag.fractionX = (x + drag.size.x) / displaySize.x;
        drag.fractionY = (y + drag.size.y * 0.5f) / displaySize.y;
    }
    CURSORINFO shown = {sizeof(shown)};
    if ((isOver || drag.isDragging) && GetCursorInfo(&shown) && (shown.flags & CURSOR_SHOWING) == 0) {
        DrawCursor(cursor);
    }
    return isOver || drag.isDragging;
}

// The back buffer as hud_shot_NAME.bmp next to csgo.exe. A window capture is black while the display sleeps; this
// isn't.
void SaveShot(IDirect3DDevice9* device, IDirect3DSurface9* backBuffer, const char* name) {
    D3DSURFACE_DESC description = {};
    IDirect3DSurface9* resolved = nullptr;
    IDirect3DSurface9* copy = nullptr;
    D3DLOCKED_RECT locked = {};
    bool isSaved = false;
    if (SUCCEEDED(backBuffer->GetDesc(&description)) &&
        SUCCEEDED(device->CreateRenderTarget(description.Width, description.Height, description.Format,
                                             D3DMULTISAMPLE_NONE, 0, FALSE, &resolved, nullptr)) &&
        SUCCEEDED(device->StretchRect(backBuffer, nullptr, resolved, nullptr, D3DTEXF_NONE)) &&
        SUCCEEDED(device->CreateOffscreenPlainSurface(description.Width, description.Height, description.Format,
                                                      D3DPOOL_SYSTEMMEM, &copy, nullptr)) &&
        SUCCEEDED(device->GetRenderTargetData(resolved, copy)) &&
        SUCCEEDED(copy->LockRect(&locked, nullptr, D3DLOCK_READONLY))) {
        char path[128];
        snprintf(path, sizeof(path), "hud_shot_%s.bmp", name);
        FILE* file = nullptr;
        if (fopen_s(&file, path, "wb") == 0 && file != nullptr) {
            BITMAPFILEHEADER fileHeader = {};
            BITMAPINFOHEADER info = {};
            info.biSize = sizeof(info);
            info.biWidth = (LONG)description.Width;
            info.biHeight = -(LONG)description.Height;
            info.biPlanes = 1;
            info.biBitCount = 32;
            fileHeader.bfType = 0x4D42;
            fileHeader.bfOffBits = sizeof(fileHeader) + sizeof(info);
            fileHeader.bfSize = fileHeader.bfOffBits + description.Width * description.Height * 4;
            fwrite(&fileHeader, sizeof(fileHeader), 1, file);
            fwrite(&info, sizeof(info), 1, file);
            for (UINT row = 0; row < description.Height; row++) {
                fwrite((const char*)locked.pBits + row * locked.Pitch, 4, description.Width, file);
            }
            fclose(file);
            isSaved = true;
        }
        copy->UnlockRect();
    }
    HudLog("shot %s: %s, %ux%u format %d", name, isSaved ? "saved" : "FAILED", description.Width, description.Height,
           (int)description.Format);
    if (copy != nullptr) {
        copy->Release();
    }
    if (resolved != nullptr) {
        resolved->Release();
    }
}

void Draw(IDirect3DDevice9* device) {
    if (!isImguiReady) {
        D3DDEVICE_CREATION_PARAMETERS parameters = {};
        if (FAILED(device->GetCreationParameters(&parameters))) {
            return;
        }
        ImGui::CreateContext();
        ImGui::GetIO().IniFilename = nullptr;
        // CS:GO owns the cursor.
        ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
        gameWindow = parameters.hFocusWindow;
        // The default font first: the panel's faces are added after it (hud_fonts.h).
        ImGui::GetIO().Fonts->AddFontDefault();
        HudLoadFonts("");
        ImGui_ImplWin32_Init(parameters.hFocusWindow);
        ImGui_ImplDX9_Init(device);
        isImguiReady = true;
        HudLog("ImGui ready, thread %lu", GetCurrentThreadId());
    }

    ImGui_ImplDX9_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    ImVec2 displaySize = ImGui::GetIO().DisplaySize;
    bool isHighlighted = UpdateDrag(displaySize);
    HudPanelStyle style = {drag.fractionX, drag.fractionY, isHighlighted, kPanelOpacity, 1.f};
    HudPanelLayout drawn = DrawHudPanel(style, displaySize);
    drag.position = drawn.position;
    drag.size = drawn.size;
    ImGui::EndFrame();
    ImGui::Render();

    IDirect3DSurface9* backBuffer = nullptr;
    IDirect3DSurface9* previousTarget = nullptr;
    DWORD srgb = 0;
    device->GetRenderState(D3DRS_SRGBWRITEENABLE, &srgb);
    device->GetRenderTarget(0, &previousTarget);
    if (SUCCEEDED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &backBuffer)) && backBuffer != nullptr) {
        device->SetRenderTarget(0, backBuffer);
        device->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
        if (SUCCEEDED(device->BeginScene())) {
            ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
            originalEndScene(device);
        }
        device->SetRenderState(D3DRS_SRGBWRITEENABLE, srgb);
        device->SetRenderTarget(0, previousTarget);
        if (pendingShot[0] != '\0') {
            SaveShot(device, backBuffer, pendingShot);
            pendingShot[0] = '\0';
        }
        backBuffer->Release();
    }
    if (previousTarget != nullptr) {
        previousTarget->Release();
    }
}

HRESULT __stdcall NewPresent(IDirect3DDevice9* device, const RECT* source, const RECT* destination, HWND window,
                             const RGNDATA* dirty) {
    Draw(device);
    return originalPresent(device, source, destination, window, dirty);
}

HRESULT __stdcall NewReset(IDirect3DDevice9* device, D3DPRESENT_PARAMETERS* parameters) {
    if (isImguiReady) {
        ImGui_ImplDX9_InvalidateDeviceObjects();
    }
    HRESULT result = originalReset(device, parameters);
    if (isImguiReady && SUCCEEDED(result)) {
        ImGui_ImplDX9_CreateDeviceObjects();
    }
    return result;
}

HRESULT __stdcall NewEndScene(IDirect3DDevice9* device) { return originalEndScene(device); }

// Bytes of whole instructions covering the first five, for the few position-independent ones a prologue starts
// with. 0 when an instruction isn't one of them.
int PrologueLength(const unsigned char* code) {
    int length = 0;
    while (length < 5) {
        const unsigned char* c = code + length;
        if (c[0] == 0x8B && (c[1] == 0xFF || c[1] == 0xEC)) {
            length += 2;  // mov edi,edi / mov ebp,esp
        } else if (c[0] >= 0x50 && c[0] <= 0x57) {
            length += 1;  // push reg
        } else if (c[0] == 0x6A) {
            length += 2;  // push imm8
        } else if (c[0] == 0x68 || (c[0] >= 0xB8 && c[0] <= 0xBF)) {
            length += 5;  // push imm32 / mov reg,imm32
        } else if (c[0] == 0x83 && c[1] == 0xEC) {
            length += 3;  // sub esp,imm8
        } else if (c[0] == 0x81 && c[1] == 0xEC) {
            length += 6;  // sub esp,imm32
        } else {
            return 0;
        }
    }
    return length;
}

// A device's vtable is its own copy, but the functions behind it are shared: jump from the function's first bytes
// to ours. Returns the way to call the original, or NULL when the first bytes aren't a known shape.
void* Detour(const char* name, void* target, void* replacement) {
    unsigned char* code = (unsigned char*)target;
    unsigned char* trampoline =
        (unsigned char*)VirtualAlloc(nullptr, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (trampoline == nullptr) {
        return nullptr;
    }
    int length = PrologueLength(code);
    if (length >= 5) {
        memcpy(trampoline, code, length);
        trampoline[length] = 0xE9;
        int back = (int)((code + length) - (trampoline + length + 5));
        memcpy(trampoline + length + 1, &back, 4);
    } else if (code[0] == 0xE9) {
        // The Steam overlay already jumps from here: go on to its target.
        int theirs;
        memcpy(&theirs, code + 1, 4);
        trampoline[0] = 0xE9;
        int onward = (int)((code + 5 + theirs) - (trampoline + 5));
        memcpy(trampoline + 1, &onward, 4);
    } else {
        HudLog("%s starts %02X %02X %02X %02X %02X: not hooked", name, code[0], code[1], code[2], code[3], code[4]);
        return nullptr;
    }
    DWORD oldProtect = 0;
    if (!VirtualProtect(code, 5, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        HudLog("VirtualProtect failed for %s: %lu", name, GetLastError());
        return nullptr;
    }
    unsigned char jump[5] = {0xE9};
    int forward = (int)((unsigned char*)replacement - (code + 5));
    memcpy(jump + 1, &forward, 4);
    memcpy(code, jump, 5);
    VirtualProtect(code, 5, oldProtect, &oldProtect);
    FlushInstructionCache(GetCurrentProcess(), code, 5);
    return trampoline;
}

// A throwaway device gives us the addresses of d3d9.dll's device functions.
void HookDirect3D() {
    areHooksTried = true;
    IDirect3D9* d3d = Direct3DCreate9(D3D_SDK_VERSION);
    if (d3d == nullptr) {
        HudLog("Direct3DCreate9 failed");
        return;
    }
    D3DPRESENT_PARAMETERS parameters = {};
    parameters.Windowed = TRUE;
    parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
    parameters.BackBufferFormat = D3DFMT_UNKNOWN;
    parameters.hDeviceWindow = GetDesktopWindow();
    IDirect3DDevice9* device = nullptr;
    HRESULT result =
        d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_NULLREF, GetDesktopWindow(),
                          D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_NOWINDOWCHANGES, &parameters, &device);
    if (FAILED(result) || device == nullptr) {
        HudLog("throwaway device failed: 0x%08lX", result);
        d3d->Release();
        return;
    }
    void** vtable = *(void***)device;
    void* present = vtable[kPresentIndex];
    void* reset = vtable[kResetIndex];
    void* endScene = vtable[kEndSceneIndex];
    device->Release();
    d3d->Release();
    // EndScene first: Draw calls the original.
    originalEndScene = (EndSceneFn)Detour("EndScene", endScene, (void*)&NewEndScene);
    originalReset = originalEndScene ? (ResetFn)Detour("Reset", reset, (void*)&NewReset) : nullptr;
    originalPresent = originalReset ? (PresentFn)Detour("Present", present, (void*)&NewPresent) : nullptr;
    HudLog("Direct3D 9 hooked: EndScene %d Reset %d Present %d", originalEndScene != nullptr, originalReset != nullptr,
           originalPresent != nullptr);
}

// Test runs: hud_csgo_script.txt next to csgo.exe holds one console command a line. The first runs after 300 drawn
// frames, the rest 30 apart; a "demo_gototick N" line waits for tick N first. Not sent to the console: "hud_wait N"
// waits for tick N, "hud_shot NAME" saves a screenshot, "hud_sleep MS" waits, "hud_now CMD" sends CMD with no
// wait after it, "hud_unhide NAME" makes a development-only variable settable.
void RunScript() {
    static FILE* script = nullptr;
    static bool isOpened = false;
    static long drawn = 0;
    static long next = 300;
    static int waitTick = -1;
    static ULONGLONG sleepUntil = 0;
    if (!isOpened) {
        isOpened = true;
        fopen_s(&script, "hud_csgo_script.txt", "r");
    }
    drawn++;
    if (script == nullptr || drawn < next || GetTickCount64() < sleepUntil) {
        return;
    }
    if (waitTick >= 0) {
        if (engine->GetDemoPlaybackTick() < waitTick) {
            return;
        }
        HudLog("tick %d reached at %d", waitTick, engine->GetDemoPlaybackTick());
        waitTick = -1;
        next = drawn + 30;
        return;
    }
    char line[256];
    if (fgets(line, sizeof(line), script) == nullptr) {
        HudLog("script done at tick %d", engine->GetDemoPlaybackTick());
        fclose(script);
        script = nullptr;
        return;
    }
    line[strcspn(line, "\r\n")] = '\0';
    next = drawn + 30;
    int sleepMs = 0;
    if (sscanf_s(line, "hud_sleep %d", &sleepMs) == 1) {
        next = drawn + 1;
        sleepUntil = GetTickCount64() + sleepMs;
        return;
    }
    if (strncmp(line, "hud_now ", 8) == 0) {  // sent at once, without the 30 frames before the next line
        engine->ExecuteClientCmd(line + 8);
        HudLog("sent %s", line + 8);
        next = drawn + 1;
        return;
    }
    if (strncmp(line, "hud_unhide ", 11) == 0) {  // a development-only console variable, for checks on a local server
        ConCommandBase* command = g_pCVar != nullptr ? g_pCVar->FindCommandBase(line + 11) : nullptr;
        if (command != nullptr) {
            command->RemoveFlags(FCVAR_DEVELOPMENTONLY | FCVAR_HIDDEN);
        }
        HudLog("unhide %s: %s", line + 11, command != nullptr ? "done" : "not found");
        return;
    }
    if (strncmp(line, "hud_shot ", 9) == 0) {
        strncpy_s(pendingShot, line + 9, _TRUNCATE);
        return;
    }
    if (sscanf_s(line, "hud_wait %d", &waitTick) == 1) {
        return;
    }
    engine->ExecuteClientCmd(line);
    HudLog("sent %s at tick %d", line, engine->GetDemoPlaybackTick());
    sscanf_s(line, "demo_gototick %d", &waitTick);
}

// The panel's switches as console variables under CS2's names (hud_settings.h), "hud_shot_info 1" for the shot row.
// Not saved: CS:GO would write them into the Steam account's config.
ConVar* toggleVars[kHudToggleCount] = {};

template <int index>
void OnToggle(IConVar*, const char*, float) {
    if (toggleVars[index] != nullptr) {
        HudSetOn((HudToggle)index, toggleVars[index]->GetBool());
    }
}

template <size_t... indices>
void MakeToggleVars(std::index_sequence<indices...>) {
    // CS:GO hides a console variable without FCVAR_RELEASE.
    ((toggleVars[indices] = new ConVar(kHudToggles[indices].name, kHudToggles[indices].isOnByDefault ? "1" : "0",
                                       FCVAR_RELEASE, kHudToggles[indices].help, &OnToggle<(int)indices>)),
     ...);
}

}  // namespace hud_csgo

using namespace hud_csgo;

void HudCsgoLoad(CreateInterfaceFn engineFactory) {
    DeleteFileA("hud_csgo.log");
    HudLog("CS:GO HUD loaded");
    MakeToggleVars(std::make_index_sequence<kHudToggleCount>());
    auto* events = (IGameEventManager2*)engineFactory(INTERFACEVERSION_GAMEEVENTSMANAGER2, nullptr);
    hasGameEvents = events != nullptr && events->AddListener(&eventListener, "weapon_fire", false) &&
                    events->AddListener(&eventListener, "player_hurt", false);
    HudLog("game events: %s", hasGameEvents ? "listening" : "none, shots by the magazine");
    char name[16];
    if (GetEnvironmentVariableA("HUD_CSV", name, sizeof(name)) > 0 && fopen_s(&csv, "hud_csgo.csv", "w") == 0 &&
        csv != nullptr) {
        fputs(
            "tick,name,speed,buttons,max_speed,threshold,on_ground,scoped,weapon,weapon_mode,velocity_modifier,"
            "tick_interval,is_hit,field_speed,is_received,weapon_live,has_buttons,snapshot_ticks,is_gap\n",
            csv);
        if (fopen_s(&shotsCsv, "hud_csgo_shots.csv", "w") == 0 && shotsCsv != nullptr) {
            fputs(
                "tick,name,weapon,shots,verdict,speed,threshold,burst_shot,on_ground,cause,penalty_before,hits_enemy,"
                "weapon_live_before,magazine_shots\n",
                shotsCsv);
        }
        if (fopen_s(&timingCsv, "hud_csgo_timing.csv", "w") == 0 && timingCsv != nullptr) {
            fputs("tick,name,verdict,ticks_accurate_before,ticks_until_accurate,stop_from_hit\n", timingCsv);
        }
    }
}

void HudCsgoFrameStage(void* clientDll, int stage) {
    if (!areOffsetsTried) {
        FindOffsets(clientDll);
    }
    if (!areHooksTried) {
        HookDirect3D();
    }
    if (stage == FRAME_NET_UPDATE_END) {
        ReadTick();
    } else if (stage == FRAME_RENDER_END) {
        FindSpectated();
        RunScript();
        if (csv != nullptr) {
            fflush(csv);
        }
    }
}
