// The counter-strafe panel in CS:GO: reads the spectated player from the game each tick, publishes the panel's frame
// and draws it with ImGui on Direct3D 9. The panel itself is plugin/cs2-server-plugin's hud_panel.cpp.
#include "hud_csgo.h"

#include <d3d9.h>
#include <windows.h>

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "backends/imgui_impl_dx9.h"
#include "backends/imgui_impl_win32.h"
#include "cdll_int.h"
#include "client_class.h"
#include "dt_recv.h"
#include "edict.h"
#include "game/server/iplayerinfo.h"
#include "hud_fonts.h"
#include "hud_game_shot.h"
#include "hud_input_bits.h"
#include "hud_panel.h"
#include "hud_panel_frame.h"
#include "hud_shots.h"
#include "hud_weapon.h"
#include "icliententity.h"
#include "icliententitylist.h"
#include "imgui.h"

extern IVEngineClient14* engine;
extern IClientEntityList* clientEntityList;
extern IPlayerInfoManager* playerInfoManager;

namespace {

// Vtable slots of the final CS:GO build. hl2sdk's headers are a slot or more off for IBaseClientDLL.
constexpr int kGetAllClassesIndex = 8;
constexpr int kGetLocalPlayerIndex = 12;
constexpr int kWorldToScreenMatrixIndex = 37;
constexpr int kResetIndex = 16;
constexpr int kPresentIndex = 17;
constexpr int kEndSceneIndex = 42;

constexpr int kMaxPlayers = 64;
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
        } else if (strcmp(c->m_pNetworkName, "CWeaponCSBase") == 0) {
            offsets.itemDefinitionIndex = FindOffset(table, "m_iItemDefinitionIndex", 0, 0);
            offsets.weaponMode = FindOffset(table, "m_weaponMode", 0, 0);
            offsets.clip = FindOffset(table, "m_iClip1", 0, 0);
            offsets.lastShotTime = FindOffset(table, "m_fLastShotTime", 0, 0);
            offsets.accuracyPenalty = FindOffset(table, "m_fAccuracyPenalty", 0, 0);
            offsets.recoilIndex = FindOffset(table, "m_flRecoilIndex", 0, 0);
            HudLog("weapon offsets: clip 0x%X lastShotTime 0x%X accuracyPenalty 0x%X recoilIndex 0x%X", offsets.clip,
                   offsets.lastShotTime, offsets.accuracyPenalty, offsets.recoilIndex);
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

void FindSpectated() {
    spectatedSlot = 0;
    float camera[3];
    if (!offsets.HasPlayer() || !CameraOrigin(camera)) {
        return;
    }
    float best = 1e9f;
    float bestAllowed = 0;
    int nearest = 0;
    for (int i = 1; i <= kMaxPlayers; i++) {
        void* player = LivingPlayer(i);
        if (player == nullptr) {
            continue;
        }
        float dx = Field<float>(player, offsets.origin) - camera[0];
        float dy = Field<float>(player, offsets.origin + 4) - camera[1];
        float height = camera[2] - Field<float>(player, offsets.origin + 8);
        float vz = Field<float>(player, offsets.velocity + 8);
        // In the air the feet trail too.
        float slack = kInEyeLagSeconds * fabsf(vz);
        if (height < kInEyeMinHeight - slack || height > kInEyeMaxHeight + slack) {
            continue;
        }
        float distance = sqrtf(dx * dx + dy * dy);
        if (distance < best) {
            float vx = Field<float>(player, offsets.velocity);
            float vy = Field<float>(player, offsets.velocity + 4);
            best = distance;
            bestAllowed = kInEyeBaseDistance + kInEyeLagSeconds * sqrtf(vx * vx + vy * vy);
            if (bestAllowed > kInEyeMaxDistance) {
                bestAllowed = kInEyeMaxDistance;
            }
            nearest = i;
        }
    }
    if (nearest != 0 && best < bestAllowed) {
        spectatedSlot = nearest;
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

// What the tick before held: a shot is judged by it (hud_shots.h, HudShotLimit).
struct TickBefore {
    int tick = -1;
    HudShotLimit limit;
    HudRecoveryInput recovery;
    int modeIndex = 0;
    int isOnGround = -1;
    bool hasPenalty = false;
    float penalty = 0.f;
    bool hasRecoilIndex = false;
    float recoilIndex = 0.f;
};

HudShotDetector& shotDetector = *new HudShotDetector();
HudShotTracker& shotTracker = *new HudShotTracker();
TickBefore tickBefore;

void ClearPanel() {
    panelFrame.hasPlayer = false;
    panelFrame.history.Clear();
    panelFrame.shots.Clear();
    shotTracker.Clear();
    shotDetector.Reset();
    tickBefore = TickBefore();
    shownTick = -1;
    shownSlot = 0;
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

// After the tick's network update, on the game's main thread.
void ReadTick() {
    int tick = engine->GetDemoPlaybackTick();
    void* player = spectatedSlot != 0 && offsets.HasPlayer() ? LivingPlayer(spectatedSlot) : nullptr;
    if (!engine->IsPlayingDemo() || player == nullptr) {
        if (panelFrame.hasPlayer || shownSlot != 0) {
            ClearPanel();
            HudPublishPanelFrame(panelFrame);
        }
        return;
    }
    if (spectatedSlot != shownSlot || tick < shownTick) {
        ClearPanel();
        shownSlot = spectatedSlot;
    }
    if (tick == shownTick) {
        return;
    }

    float x = Field<float>(player, offsets.velocity);
    float y = Field<float>(player, offsets.velocity + 4);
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
    reading.hasButtons = offsets.oldButtons >= 0;
    reading.buttons = ((uint64_t)csgoButtons & kSharedButtons) | (csgoButtons & kCsgoInSpeed ? kHudInSpeed : 0);
    reading.isOnGround = flags >= 0 ? (flags & kFlagOnGround) != 0 : -1;
    reading.velocityModifier = offsets.velocityModifier >= 0 ? Field<float>(player, offsets.velocityModifier) : 1.f;

    float interval = TickInterval();
    panelFrame.hasPlayer = true;
    panelFrame.tickInterval = HudTickIntervalOrDefault(interval);
    panelFrame.tickFraction = 1.f;
    HudShowReading(reading, &shownTick, &panelFrame);

    // Shots, as hud_state.cpp counts and judges them without a game record: by the magazine and the last shot's
    // time, with the tick before's limit, weapon and penalty.
    HudShotLimit tickLimit = {limit.showsThreshold, limit.threshold, false};
    HudRecoveryInput tickRecovery;
    tickRecovery.itemDef = held.weapon != nullptr ? held.weapon->itemDefinitionIndex : (uint16_t)0;
    tickRecovery.weaponMode = (int8_t)HudFireMode(weaponMode);
    tickRecovery.isCrouched = (int8_t)(flags >= 0 ? (flags & kFlagDucking) != 0 : -1);
    if (held.itemDefinitionIndex > 0) {
        tickRecovery.heldItemDef = (uint16_t)held.itemDefinitionIndex;
        tickRecovery.heldModeIndex = HudIsGameModeKnown(held.weapon, weaponMode, isScoped)
                                         ? (int8_t)HudGameModeIndex(held.weapon, limit.modeIndex)
                                         : (int8_t)-1;
    }
    bool isBeforeRecent =
        tickBefore.tick >= 0 && tick > tickBefore.tick && tick - tickBefore.tick <= kHudMaxShotUpdateTicks;
    HudShotLimit shotLimit = isBeforeRecent ? tickBefore.limit : tickLimit;
    HudRecoveryInput shotRecovery = HudShotRecovery(isBeforeRecent ? &tickBefore.recovery : nullptr, tickRecovery);

    int shots =
        shotDetector.Update(tick, spectatedSlot, held.handle, held.clip, held.hasLastShotTime, held.lastShotTime);
    HudShotGame game;
    bool hasGame = shots > 0 && shotLimit.hasThreshold;
    if (hasGame) {
        HudShotFacts facts;
        facts.weapon = shotRecovery.itemDef != 0 ? FindHudWeapon(shotRecovery.itemDef) : nullptr;
        facts.modeIndex = isBeforeRecent ? tickBefore.modeIndex : limit.modeIndex;
        facts.isOnGround = reading.isOnGround;
        facts.wasOnGround = isBeforeRecent ? tickBefore.isOnGround : -1;
        facts.isCrouched = tickRecovery.isCrouched;
        facts.hasPenaltyBefore = isBeforeRecent && tickBefore.hasPenalty;
        facts.penaltyBefore = tickBefore.penalty;
        facts.hasRecoilIndexBefore = isBeforeRecent && tickBefore.hasRecoilIndex;
        facts.recoilIndexBefore = tickBefore.recoilIndex;
        game = HudJudgeShot(facts, panelFrame.tickInterval);
    }
    shotTracker.SetTickInterval(panelFrame.tickInterval);
    shotTracker.Update(tick, reading.speed, limit.threshold, limit.showsThreshold, reading.isOnGround, shots, shotLimit,
                       false, shotRecovery, hasGame ? &game : nullptr);
    panelFrame.shots = shotTracker;
    HudPublishPanelFrame(panelFrame);

    char name[64] = "";
    if (csv != nullptr || (shotsCsv != nullptr && hasGame)) {
        SpectatedName(name, sizeof(name));
    }
    if (shotsCsv != nullptr && hasGame) {
        const HudJudgedShot& added = shotTracker.LastAdded();
        const HudShotSummary& burst = shotTracker.Summary();
        const HudWeaponSpeed* gun = shotRecovery.itemDef != 0 ? FindHudWeapon(shotRecovery.itemDef) : nullptr;
        fprintf(shotsCsv, "%d,%s,%s,%d,%s,%.4f,%.2f,%d,%d,%s,%.6f\n", tick, name, gun != nullptr ? gun->className : "",
                shots, HudShotVerdictName(added.verdict), reading.speed, burst.threshold, burst.burstShots,
                reading.isOnGround, HudFreshCauseName(added.freshCause), tickBefore.penalty);
        fflush(shotsCsv);
    }

    // Test runs: a screenshot a quarter second after a judged shot, at most one a second.
    static int shotAtTick = -1;
    static int lastAutoShot = -100000;
    if (shotsCsv != nullptr && hasGame && shotAtTick < 0 &&
        tick - lastAutoShot > (int)(1.f / panelFrame.tickInterval)) {
        shotAtTick = tick + (int)(0.25f / panelFrame.tickInterval);
    }
    if (shotAtTick >= 0 && tick >= shotAtTick && pendingShot[0] == '\0') {
        snprintf(pendingShot, sizeof(pendingShot), "after_%d", tick);
        lastAutoShot = tick;
        shotAtTick = -1;
    }

    tickBefore.tick = tick;
    tickBefore.limit = tickLimit;
    tickBefore.recovery = tickRecovery;
    tickBefore.modeIndex = limit.modeIndex;
    tickBefore.isOnGround = reading.isOnGround;
    tickBefore.hasPenalty = held.hasPenalty;
    tickBefore.penalty = held.penalty;
    tickBefore.hasRecoilIndex = held.hasRecoilIndex;
    tickBefore.recoilIndex = held.recoilIndex;

    if (csv != nullptr) {
        fprintf(csv, "%d,%s,%.4f,%d,%.1f,%.2f,%d,%d,%s,%d,%.4f,%.6f\n", tick, name, reading.speed, csgoButtons,
                reading.maxSpeed, reading.threshold, reading.isOnGround, isScoped, className ? className : "",
                weaponMode, reading.velocityModifier, interval);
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
    HudPanelStyle style = {kPanelFractionX, kPanelFractionY, false, kPanelOpacity, 1.f};
    DrawHudPanel(style, ImGui::GetIO().DisplaySize);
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
// frames, the rest 500 apart; a "demo_gototick N" line waits for tick N first, and "hud_shot NAME" saves a
// screenshot instead of going to the console.
void RunScript() {
    static FILE* script = nullptr;
    static bool isOpened = false;
    static long drawn = 0;
    static long next = 300;
    static int waitTick = -1;
    if (!isOpened) {
        isOpened = true;
        fopen_s(&script, "hud_csgo_script.txt", "r");
    }
    drawn++;
    if (script == nullptr || drawn < next) {
        return;
    }
    if (waitTick >= 0) {
        if (engine->GetDemoPlaybackTick() < waitTick) {
            return;
        }
        waitTick = -1;
        next = drawn + 500;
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
    if (strncmp(line, "hud_shot ", 9) == 0) {
        strncpy_s(pendingShot, line + 9, _TRUNCATE);
        next = drawn + 100;
        return;
    }
    engine->ExecuteClientCmd(line);
    HudLog("sent %s at tick %d", line, engine->GetDemoPlaybackTick());
    next = drawn + 500;
    sscanf_s(line, "demo_gototick %d", &waitTick);
}

}  // namespace

void HudCsgoLoad() {
    DeleteFileA("hud_csgo.log");
    HudLog("CS:GO HUD loaded");
    char name[16];
    if (GetEnvironmentVariableA("HUD_CSV", name, sizeof(name)) > 0 && fopen_s(&csv, "hud_csgo.csv", "w") == 0 &&
        csv != nullptr) {
        fputs(
            "tick,name,speed,buttons,max_speed,threshold,on_ground,scoped,weapon,weapon_mode,velocity_modifier,"
            "tick_interval\n",
            csv);
        if (fopen_s(&shotsCsv, "hud_csgo_shots.csv", "w") == 0 && shotsCsv != nullptr) {
            fputs("tick,name,weapon,shots,verdict,speed,threshold,burst_shot,on_ground,cause,penalty_before\n",
                  shotsCsv);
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
