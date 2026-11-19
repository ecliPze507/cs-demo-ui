// Spike: can the CS:GO plugin draw with ImGui on Direct3D 9 and read a player's speed from the game's networked
// fields? Not the panel. Everything it learns goes to hud_spike.log next to csgo.exe.
#include "hud_spike.h"

#include <d3d9.h>
#include <windows.h>

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "backends/imgui_impl_dx9.h"
#include "backends/imgui_impl_win32.h"
#include "cdll_int.h"
#include "client_class.h"
#include "dt_recv.h"
#include "icliententity.h"
#include "icliententitylist.h"
#include "imgui.h"

extern IVEngineClient14* engine;
extern IClientEntityList* clientEntityList;

void RunScript();

namespace {

constexpr int kGetAllClassesIndex = 8;
constexpr int kResetIndex = 16;
constexpr int kPresentIndex = 17;
constexpr int kEndSceneIndex = 42;
constexpr int kMaxPlayers = 64;
constexpr int kLifeAlive = 0;

std::mutex logMutex;

void SpikeLog(const char* format, ...) {
    char line[1024];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    std::lock_guard<std::mutex> lock(logMutex);
    FILE* file = nullptr;
    if (fopen_s(&file, "hud_spike.log", "a") == 0 && file != nullptr) {
        fprintf(file, "%s\n", line);
        fclose(file);
    }
}

struct Offsets {
    int velocity = -1;
    int lifeState = -1;
    int health = -1;
    int observerTarget = -1;
    int observerMode = -1;
    int oldButtons = -1;
    int origin = -1;
    int viewOffsetZ = -1;
};

struct PlayerRow {
    int slot;
    char name[64];
    float speed;
    int health;
    int buttons;
    bool spectated;
};

struct Snapshot {
    int tick = -1;
    int localPlayer = 0;
    int observerMode = -1;
    int observerTarget = -1;
    std::vector<PlayerRow> players;
};

Offsets offsets;
bool offsetsTried = false;
std::mutex snapshotMutex;
Snapshot shared;
int stageCounts[8] = {};
int noEntity, dormant, noBase, notAlive, noInfo;
// The player whose eyes the camera sits in, 0 when none (free or chase camera). Main thread only.
int nearestSlot = 0;
float nearestDistance = -1;
// Copies for the overlay (same thread in practice, see the log's thread ids).
float shownCamera[3] = {};
int shownNearest = 0;
float shownNearestDistance = -1;
int spectatedSlot = 0;
float spectatedDistance = 0;
float cameraOrigin[3] = {};
constexpr int kWorldToScreenMatrixIndex = 37;
// The camera is at the player's drawn eyes, which trail the networked position by the interpolation delay:
// 8 units at 250 u/s in the first runs. Allowed: a base plus what the player covers in kInEyeLagSeconds.
constexpr float kInEyeBaseDistance = 12.0f;
constexpr float kInEyeLagSeconds = 0.12f;
constexpr float kInEyeMaxDistance = 72.0f;
bool logSlots = false;
long frames = 0;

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

void FindOffsets(void* clientDll) {
    offsetsTried = true;
    typedef ClientClass*(__thiscall * GetAllClassesFn)(void*);
    auto getAllClasses = (GetAllClassesFn)(*(void***)clientDll)[kGetAllClassesIndex];
    int classes = 0;
    for (ClientClass* c = getAllClasses(clientDll); c != nullptr && classes < 2000; c = c->m_pNext, classes++) {
        if (c->m_pNetworkName == nullptr || strcmp(c->m_pNetworkName, "CCSPlayer") != 0) {
            continue;
        }
        RecvTable* table = c->m_pRecvTable;
        offsets.velocity = FindOffset(table, "m_vecVelocity[0]", 0, 0);
        offsets.lifeState = FindOffset(table, "m_lifeState", 0, 0);
        offsets.health = FindOffset(table, "m_iHealth", 0, 0);
        offsets.observerTarget = FindOffset(table, "m_hObserverTarget", 0, 0);
        offsets.observerMode = FindOffset(table, "m_iObserverMode", 0, 0);
        offsets.oldButtons = FindOffset(table, "m_nOldButtons", 0, 0);
        offsets.origin = FindOffset(table, "m_vecOrigin", 0, 0);
        offsets.viewOffsetZ = FindOffset(table, "m_vecViewOffset[2]", 0, 0);
        SpikeLog("origin 0x%X viewOffsetZ 0x%X", offsets.origin, offsets.viewOffsetZ);
        SpikeLog(
            "CCSPlayer table %s: velocity 0x%X lifeState 0x%X health 0x%X observerTarget 0x%X observerMode 0x%X "
            "oldButtons 0x%X",
            table->m_pNetTableName, offsets.velocity, offsets.lifeState, offsets.health, offsets.observerTarget,
            offsets.observerMode, offsets.oldButtons);
    }
    SpikeLog("client classes walked: %d", classes);
}

template <typename T>
T Field(void* entity, int offset) {
    T value;
    memcpy(&value, (char*)entity + offset, sizeof(T));
    return value;
}

void* PlayerEntity(int index) {
    IClientEntity* entity = clientEntityList->GetClientEntity(index);
    if (entity == nullptr) {
        noEntity++;
        return nullptr;
    }
    void* base = entity->GetBaseEntity();
    if (base != nullptr && logSlots) {
        SpikeLog("  slot %d: entindex %d IsDormant %d byte 0xED %d health %d lifeState %d", index, entity->entindex(),
                 entity->IsDormant(), Field<unsigned char>(base, 0xED),
                 offsets.health >= 0 ? Field<int>(base, offsets.health) : -1,
                 offsets.lifeState >= 0 ? Field<unsigned char>(base, offsets.lifeState) : -1);
    }
    if (base != nullptr && Field<unsigned char>(base, 0xED) != 0) {
        dormant++;
        return nullptr;
    }
    if (base == nullptr) {
        noBase++;
    }
    return base;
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

void* PlayerEntity(int index);

// Runs after the frame's view is set up.
void FindSpectated() {
    spectatedSlot = 0;
    spectatedDistance = -1;
    if (offsets.origin < 0 || offsets.viewOffsetZ < 0 || !CameraOrigin(cameraOrigin)) {
        return;
    }
    float best = 1e9f;
    float bestAllowed = 0;
    nearestSlot = 0;
    for (int i = 1; i <= kMaxPlayers; i++) {
        void* player = PlayerEntity(i);
        if (player == nullptr || Field<unsigned char>(player, offsets.lifeState) != kLifeAlive) {
            continue;
        }
        float dx = Field<float>(player, offsets.origin) - cameraOrigin[0];
        float dy = Field<float>(player, offsets.origin + 4) - cameraOrigin[1];
        float dz =
            Field<float>(player, offsets.origin + 8) + Field<float>(player, offsets.viewOffsetZ) - cameraOrigin[2];
        float distance = sqrtf(dx * dx + dy * dy + dz * dz);
        if (distance < best) {
            float vx = Field<float>(player, offsets.velocity);
            float vy = Field<float>(player, offsets.velocity + 4);
            float vz = Field<float>(player, offsets.velocity + 8);
            best = distance;
            bestAllowed = kInEyeBaseDistance + kInEyeLagSeconds * sqrtf(vx * vx + vy * vy + vz * vz);
            if (bestAllowed > kInEyeMaxDistance) {
                bestAllowed = kInEyeMaxDistance;
            }
            nearestSlot = i;
        }
    }
    nearestDistance = nearestSlot != 0 ? best : -1;
    if (nearestSlot != 0 && best < bestAllowed) {
        spectatedSlot = nearestSlot;
        spectatedDistance = best;
    }
    memcpy(shownCamera, cameraOrigin, sizeof(shownCamera));
    shownNearest = nearestSlot;
    shownNearestDistance = nearestDistance;
}

void ReadPlayers() {
    if (offsets.velocity < 0 || offsets.lifeState < 0) {
        return;
    }
    Snapshot next;
    noEntity = dormant = noBase = notAlive = noInfo = 0;
    next.tick = engine->GetDemoPlaybackTick();
    typedef int(__thiscall * GetLocalPlayerFn)(void*);
    next.localPlayer = ((GetLocalPlayerFn)(*(void***)engine)[12])(engine);
    if (void* local = PlayerEntity(next.localPlayer)) {
        if (offsets.observerMode >= 0 && offsets.observerTarget >= 0) {
            next.observerMode = Field<int>(local, offsets.observerMode);
            next.observerTarget = Field<int>(local, offsets.observerTarget) & 0xFFF;
        }
    }
    for (int i = 1; i <= kMaxPlayers; i++) {
        void* player = PlayerEntity(i);
        if (player == nullptr) {
            continue;
        }
        if (Field<unsigned char>(player, offsets.lifeState) != kLifeAlive) {
            notAlive++;
            continue;
        }
        // player_info_t's size differs between SDK and game builds: room to spare.
        union {
            player_info_t info;
            char room[1024];
        } buffer;
        memset(&buffer, 0, sizeof(buffer));
        if (!engine->GetPlayerInfo(i, &buffer.info)) {
            noInfo++;
            continue;
        }
        PlayerRow row = {};
        row.slot = i;
        strncpy_s(row.name, buffer.info.name, _TRUNCATE);
        float x = Field<float>(player, offsets.velocity);
        float y = Field<float>(player, offsets.velocity + 4);
        row.speed = sqrtf(x * x + y * y);
        row.health = offsets.health >= 0 ? Field<int>(player, offsets.health) : -1;
        row.buttons = offsets.oldButtons >= 0 ? Field<int>(player, offsets.oldButtons) : 0;
        row.spectated = i == spectatedSlot;
        next.players.push_back(row);
    }
    static FILE* speeds = nullptr;
    static int lastTick = -1;
    if (speeds == nullptr) {
        fopen_s(&speeds, "hud_spike_speeds.csv", "w");
        if (speeds != nullptr) {
            fputs("tick,name,speed,buttons\n", speeds);
        }
    }
    if (speeds != nullptr && next.tick != lastTick) {
        lastTick = next.tick;
        for (const PlayerRow& row : next.players) {
            if (row.spectated) {
                fprintf(speeds, "%d,%s,%.4f,%d\n", next.tick, row.name, row.speed, row.buttons);
            }
        }
        fflush(speeds);
    }
    std::lock_guard<std::mutex> lock(snapshotMutex);
    shared = std::move(next);
}

typedef HRESULT(__stdcall* PresentFn)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
typedef HRESULT(__stdcall* ResetFn)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
typedef HRESULT(__stdcall* EndSceneFn)(IDirect3DDevice9*);
PresentFn originalPresent = nullptr;
ResetFn originalReset = nullptr;
EndSceneFn originalEndScene = nullptr;
bool hooksTried = false;
bool imguiReady = false;
long presents = 0;
long endScenes = 0;
long resets = 0;

void Draw(IDirect3DDevice9* device) {
    if (!imguiReady) {
        D3DDEVICE_CREATION_PARAMETERS parameters = {};
        if (FAILED(device->GetCreationParameters(&parameters))) {
            return;
        }
        ImGui::CreateContext();
        ImGui::GetIO().IniFilename = nullptr;
        ImGui_ImplWin32_Init(parameters.hFocusWindow);
        ImGui_ImplDX9_Init(device);
        imguiReady = true;
        SpikeLog("ImGui ready on device %p, window %p, thread %lu", device, parameters.hFocusWindow,
                 GetCurrentThreadId());
    }

    Snapshot snapshot;
    {
        std::lock_guard<std::mutex> lock(snapshotMutex);
        snapshot = shared;
    }

    ImGui_ImplDX9_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    ImGui::SetNextWindowPos(ImVec2(20, 300), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.6f);
    ImGui::Begin("CS:GO HUD spike", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs);
    ImGui::Text("CS:GO HUD spike   tick %d", snapshot.tick);
    ImGui::Text("camera %.0f %.0f %.0f  nearest eyes: slot %d at %.1f units", shownCamera[0], shownCamera[1],
                shownCamera[2], shownNearest, shownNearestDistance);
    for (const PlayerRow& row : snapshot.players) {
        if (row.spectated) {
            ImGui::TextColored(ImVec4(0.4f, 1.0f, 0.4f, 1.0f), "SPECTATED: %s  %.0f u/s", row.name, row.speed);
        }
    }
    for (const PlayerRow& row : snapshot.players) {
        ImGui::Text("%s%-16s %4.0f u/s  hp %3d  %s%s%s%s", row.spectated ? "> " : "  ", row.name, row.speed, row.health,
                    row.buttons & 8 ? "W" : "-", row.buttons & 512 ? "A" : "-", row.buttons & 16 ? "S" : "-",
                    row.buttons & 1024 ? "D" : "-");
    }
    ImGui::End();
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
        backBuffer->Release();
    }
    if (previousTarget != nullptr) {
        previousTarget->Release();
    }
}

HRESULT __stdcall NewPresent(IDirect3DDevice9* device, const RECT* source, const RECT* destination, HWND window,
                             const RGNDATA* dirty) {
    if (presents++ == 0) {
        SpikeLog("first Present on thread %lu", GetCurrentThreadId());
    }
    Draw(device);
    return originalPresent(device, source, destination, window, dirty);
}

HRESULT __stdcall NewReset(IDirect3DDevice9* device, D3DPRESENT_PARAMETERS* parameters) {
    resets++;
    SpikeLog("Reset %ld", resets);
    if (imguiReady) {
        ImGui_ImplDX9_InvalidateDeviceObjects();
    }
    HRESULT result = originalReset(device, parameters);
    if (imguiReady && SUCCEEDED(result)) {
        ImGui_ImplDX9_CreateDeviceObjects();
    }
    return result;
}

HRESULT __stdcall NewEndScene(IDirect3DDevice9* device) {
    endScenes++;
    return originalEndScene(device);
}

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

// A device's vtable is its own copy, but the functions behind it are shared: jump from the function's first five
// bytes to ours. Returns the way to call the original, or NULL when the first bytes aren't a known shape.
void* Detour(const char* name, void* target, void* replacement) {
    unsigned char* code = (unsigned char*)target;
    unsigned char* trampoline =
        (unsigned char*)VirtualAlloc(nullptr, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    SpikeLog("%s at %p starts %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X", name, target, code[0], code[1],
             code[2], code[3], code[4], code[5], code[6], code[7], code[8], code[9]);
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
        // Someone (the Steam overlay) already jumps from here: go on to their target.
        int theirs;
        memcpy(&theirs, code + 1, 4);
        trampoline[0] = 0xE9;
        int onward = (int)((code + 5 + theirs) - (trampoline + 5));
        memcpy(trampoline + 1, &onward, 4);
    } else {
        return nullptr;
    }
    DWORD oldProtect = 0;
    if (!VirtualProtect(code, 5, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        SpikeLog("VirtualProtect failed for %s: %lu", name, GetLastError());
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
    hooksTried = true;
    IDirect3D9* d3d = Direct3DCreate9(D3D_SDK_VERSION);
    if (d3d == nullptr) {
        SpikeLog("Direct3DCreate9 failed");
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
        SpikeLog("throwaway device failed: 0x%08lX", result);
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
    SpikeLog("Direct3D 9 hooked: EndScene %d Reset %d Present %d", originalEndScene != nullptr,
             originalReset != nullptr, originalPresent != nullptr);
}

}  // namespace

// The test sequence, timed on drawn frames: into live play, two other players, chase and free camera, back.
void RunScript() {
    static long drawn = 0;
    static long seekDone = 0;
    static const char* steps[] = {"spec_player s1mple", "spec_player NiKo", "spec_mode", "spec_mode", "spec_mode"};
    static int step = 0;
    drawn++;
    if (drawn == 300) {
        engine->ExecuteClientCmd("demo_gototick 40000");
        SpikeLog("sent demo_gototick 40000");
    }
    if (seekDone == 0 && drawn > 300 && engine->GetDemoPlaybackTick() >= 40000) {
        seekDone = drawn;
    }
    if (seekDone == 0 || step > 5) {
        return;
    }
    if (drawn == seekDone + 500 * (step + 1)) {
        if (step < 5) {
            engine->ExecuteClientCmd(steps[step]);
            SpikeLog("sent %s at tick %d", steps[step], engine->GetDemoPlaybackTick());
        } else {
            SpikeLog("script done at tick %d", engine->GetDemoPlaybackTick());
        }
        step++;
    }
}

void SpikeLoad() {
    DeleteFileA("hud_spike.log");
    SpikeLog("spike loaded");
}

void SpikeFrameStage(void* clientDll, int stage) {
    if (stage >= 0 && stage < 7) {
        stageCounts[stage]++;
    }
    if (!offsetsTried) {
        FindOffsets(clientDll);
    }
    if (!hooksTried) {
        HookDirect3D();
    }
    if (stage == FRAME_RENDER_END) {
        FindSpectated();
        RunScript();
        static int lastSlot = -1;
        if (spectatedSlot != lastSlot) {
            lastSlot = spectatedSlot;
            char name[64] = "none";
            {
                std::lock_guard<std::mutex> lock(snapshotMutex);
                for (const PlayerRow& row : shared.players) {
                    if (row.slot == spectatedSlot) {
                        strncpy_s(name, row.name, _TRUNCATE);
                    }
                }
            }
            SpikeLog("spectated: slot %d %s, %.1f units from the camera (%.0f %.0f %.0f), tick %d, frame %ld",
                     spectatedSlot, name, spectatedDistance, cameraOrigin[0], cameraOrigin[1], cameraOrigin[2],
                     engine->GetDemoPlaybackTick(), frames);
        }
        return;
    }
    if (stage != FRAME_NET_UPDATE_END) {
        return;
    }
    ReadPlayers();
    if (++frames % 6400 == 1) {
        std::lock_guard<std::mutex> lock(snapshotMutex);
        SpikeLog(
            "frame %ld tick %d: stages %d %d %d %d %d %d %d, presents %ld, endScenes %ld, local %d mode %d "
            "target %d, players %zu, thread %lu; of 65 slots: no entity %d, dormant %d, no base %d, not alive %d, "
            "no info %d",
            frames, shared.tick, stageCounts[0], stageCounts[1], stageCounts[2], stageCounts[3], stageCounts[4],
            stageCounts[5], stageCounts[6], presents, endScenes, shared.localPlayer, shared.observerMode,
            shared.observerTarget, shared.players.size(), GetCurrentThreadId(), noEntity, dormant, noBase, notAlive,
            noInfo);
        for (const PlayerRow& row : shared.players) {
            SpikeLog("  %s%s speed %.1f hp %d buttons 0x%X", row.spectated ? "> " : "  ", row.name, row.speed,
                     row.health, row.buttons);
        }
    }
}
