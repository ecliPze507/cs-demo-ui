// hud_preview.exe: the HUD panel drawn offscreen by the plugin's code from a HUD_CSV=1 log, saved as PNGs.
//
//   hud_preview --game C:\...\cs2-test\game --csv run.csv [--backdrop shot.png] [--size 1920x1080] [--crop]
//               [--at TICK out.png]... [--frames FROM TO dir] [--fps 30] [--timescale 1] [--settle 1]
//               [--hover] [--scale 1] [--pos 0.98,0.5] [--bench N] [--no-player out.png] [--no-input]
//               [--keyboard on|off] [--lanes on|off] [--graph-seconds 2..10] [--zoom Z] [--controls] [--cursor X,Y]
//               [--active replay_back|replay_forward_10|...|lanes_toggle|info_toggle|graph_resize|next_tick]
//               [--keys-pos X,Y] [--keys-hover] [--bad-shots POS/COUNT|waiting] [--punch DEG,SHOT,CLEAN,GONE]
//               [--steps duels|kills|deaths|bad-shots] [--step-counts DUEL,KILL,DEATH,BAD]
//               [--kill-line "LEFT|KILLER|VICTIM|RIGHT"] [--victim-view] [--menu]
//               [--replay-buttons on|off] [--hit-marks on|off] [--weapon-line on|off] [--speed-readout on|off]
//               [--limit-distance on|off] [--tagged on|off] [--time-axis on|off] [--shot-info on|off]
//               [--buttons-pos X,Y] [--buttons-hover] [--connected TICK,TICK...]
//               [--hit-punch MS] [--all-ticks on|off] [--latency on|off] [--killer-pov on|off]
//               [--killer-pov-back NAME]
//
// --zoom: the graph zoomed Z times, as by the mouse wheel. --connected: these ticks' shots hurt an enemy, and
// --hit-punch: every hit's aim punch time, for logs without shot_hits_enemy or hit_punch_ms.
// --steps: what the strip's steps go through (hud_kills.h, default duels), --bad-shots giving every mode's POS/COUNT
// and --step-counts each mode's, as the control panel lists them. --kill-line: a
// kill landed on, with --controls; " . " stands for the separator dot. --menu: the menu (≡) open; the on|off flags
// are its toggles. --killer-pov-back: in the other player's eyes, KILLER POV reads BACK TO NAME.
// --controls: the panel with the cursor out; --cursor: the cursor at that display pixel; --active: that control
// pressed. --bad-shots: the bad-shot steps' "4/17", or waiting (not indexed or lined up yet). --punch: every shot
// punched (Rule P, hud_game_shot.h) by DEG degrees, fired SHOT ms after the hit, clean at CLEAN ms, gone at GONE ms.
// --keys-pos: the keys panel's right middle point, --buttons-pos: the buttons row, as display fractions like --pos
// (default: docked); --keys-hover, --buttons-hover: their hover outline. --crop takes every panel.
//
//   hud_preview --window-states <folder> [scale]
//
// draws cs-demo-ui.exe's window in each state, from sample event lines, as window-<state>.png.
#include <d3d11.h>
#include <wincodec.h>
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "hud_fonts.h"
#include "hud_game_shot.h"
#include "hud_panel.h"
#include "hud_panel_model.h"
#include "hud_playback.h"
#include "hud_settings.h"
#include "hud_shots.h"
#include "hud_velocity.h"
#include "hud_weapon.h"
#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "ui/overlay_font.h"
#include "window_ui.h"

void Log(const char* message, ...) {
    va_list args;
    va_start(args, message);
    vprintf(message, args);
    va_end(args);
    printf("\n");
}

namespace {

struct Row {
    int tick = 0;
    double time = 0.0;
    float timescale = 1.f;
    bool isPaused = false;
    bool hasPlayer = false;
    unsigned long long steamId = 0;
    int pawn = 0;
    float speed = 0.f;
    std::string weaponClass;
    bool showsThreshold = false;
    float maxSpeed = 0.f;
    float threshold = 0.f;
    bool isScoped = false;
    uint64_t buttons = 0;
    bool hasButtons = false;
    int isOnGround = 1;
    int shots = 0;
    bool isHit = false;
    int hitPunchMs = -1;
    int hitImpactBack = 1;
    float latencyTicks = -1.f;
    int hitsEnemy = -1;
    float velocityModifier = 1.f;
};

std::vector<std::string> Split(const std::string& line) {
    std::vector<std::string> fields;
    std::stringstream stream(line);
    std::string field;
    while (std::getline(stream, field, ',')) {
        fields.push_back(field);
    }
    if (!line.empty() && line.back() == ',') {
        fields.push_back("");
    }
    return fields;
}

bool ReadCsv(const char* path, std::vector<Row>* rows) {
    std::ifstream file(path);
    std::string line;
    if (!std::getline(file, line)) {
        fprintf(stderr, "%s: empty or missing\n", path);
        return false;
    }
    std::vector<std::string> header = Split(line);
    std::map<std::string, size_t> column;
    for (size_t i = 0; i < header.size(); i++) {
        column[header[i]] = i;
    }
    const char* needed[] = {"demo_tick", "paused",       "timescale",     "steamid",         "pawn",      "alive",
                            "speed",     "weapon_class", "weapon_known",  "shows_threshold", "max_speed", "threshold",
                            "is_scoped", "buttons",      "buttons_valid", "on_ground",       "shots"};
    for (const char* name : needed) {
        if (column.find(name) == column.end()) {
            fprintf(stderr, "%s: no %s column\n", path, name);
            return false;
        }
    }

    constexpr double kTestCopyFrameSeconds = 1.0 / 37.0;
    double time = 0.0;
    int previousTick = -1;
    while (std::getline(file, line)) {
        std::vector<std::string> f = Split(line);
        if (f.size() < header.size()) {
            continue;
        }
        auto get = [&](const char* name) -> const std::string& { return f[column[name]]; };
        Row row;
        row.tick = atoi(get("demo_tick").c_str());
        float timescale = (float)atof(get("timescale").c_str());
        timescale = timescale > 0.01f ? timescale : 1.f;
        bool isPaused = get("paused") == "1";
        if (previousTick >= 0) {
            int ticks = row.tick - previousTick;
            time +=
                (ticks > 0 && ticks <= kHudMaxTickJump && !isPaused) ? ticks / 64.0 / timescale : kTestCopyFrameSeconds;
        }
        previousTick = row.tick;
        row.time = time;
        row.timescale = timescale;
        row.isPaused = isPaused;
        row.hasPlayer = get("alive") == "1" && !get("steamid").empty();
        row.steamId = strtoull(get("steamid").c_str(), nullptr, 10);
        row.pawn = atoi(get("pawn").c_str());
        row.speed = (float)atof(get("speed").c_str());
        row.weaponClass = get("weapon_class");
        row.showsThreshold = get("weapon_known") == "1" && get("shows_threshold") == "1";
        row.maxSpeed = (float)atof(get("max_speed").c_str());
        row.threshold = (float)atof(get("threshold").c_str());
        row.isScoped = get("is_scoped") == "1";
        row.buttons = strtoull(get("buttons").c_str(), nullptr, 10);
        row.hasButtons = get("buttons_valid") == "1";
        row.isOnGround = get("on_ground") == "0" ? 0 : get("on_ground") == "-1" ? -1 : 1;
        row.shots = atoi(get("shots").c_str());
        if (column.find("is_hit") != column.end()) {
            row.isHit = get("is_hit") == "1";
        }
        if (column.find("hit_punch_ms") != column.end() && !get("hit_punch_ms").empty()) {
            row.hitPunchMs = atoi(get("hit_punch_ms").c_str());
        }
        if (column.find("hit_impact_back") != column.end() && !get("hit_impact_back").empty()) {
            row.hitImpactBack = atoi(get("hit_impact_back").c_str());
        }
        if (column.find("latency_ticks") != column.end() && !get("latency_ticks").empty()) {
            row.latencyTicks = (float)atof(get("latency_ticks").c_str());
        }
        if (column.find("shot_hits_enemy") != column.end() && !get("shot_hits_enemy").empty()) {
            row.hitsEnemy = atoi(get("shot_hits_enemy").c_str());
        }
        const char* modifier = column.find("shown_modifier") != column.end() ? "shown_modifier" : "velocity_modifier";
        if (column.find(modifier) != column.end() && !get(modifier).empty()) {
            row.velocityModifier = (float)atof(get(modifier).c_str());
        }
        rows->push_back(row);
    }
    return !rows->empty();
}

static HudSteps PreviewSteps(int position, int count) {
    HudSteps steps;
    steps.state = HudStepsState::Ready;
    steps.position = position;
    steps.count = count;
    steps.hasPrevious = position >= 1 && count > 0;
    steps.hasNext = position < count;
    return steps;
}

// Mirrors hud_state.cpp's HandleSeek and PublishPanel.
struct Publisher {
    bool isInputHidden = false;
    HudSteps steps[kHudStepModeCount];
    bool hasPunch = false;
    HudShotGame punch;
    std::vector<int> connected;
    int hitPunchMs = -1;
    bool isKillSteps = true;
    bool hasKillLine = false;
    std::string killLine[4];
    bool isVictimView = false;
    bool isKillerPovReady = true;
    std::string homeName;
    HudPanelFrame frame;
    HudShotTracker tracker;
    int lastTick = -1;
    int panelTick = -1;
    unsigned long long steamId = 0;
    int pawn = 0;
    HudTickClock tickClock;
    float timescale = 1.f;
    bool isPaused = false;

    void Apply(const Row& logged) {
        Row row = logged;
        if (isInputHidden) {
            row.hasButtons = false;
            row.buttons = 0;
        }
        bool isSeek = lastTick >= 0 && (row.tick < lastTick || row.tick - lastTick > kHudMaxTickJump);
        lastTick = row.tick;
        timescale = row.timescale;
        isPaused = row.isPaused;
        if (isSeek) {
            frame.history.Clear();
            tracker.Clear();
        }

        frame.hasPlayer = row.hasPlayer;
        for (int mode = 0; mode < kHudStepModeCount; mode++) {
            frame.steps[mode] = steps[mode];
        }
        frame.isKillSteps = isKillSteps;
        frame.hasKillLine = hasKillLine;
        frame.isVictimView = isVictimView;
        frame.isKillerPovReady = isKillerPovReady || !homeName.empty();
        frame.isKillerPovBack = !homeName.empty();
        snprintf(frame.homeName, sizeof(frame.homeName), "%s", homeName.c_str());
        snprintf(frame.killLineLeft, sizeof(frame.killLineLeft), "%s", killLine[0].c_str());
        snprintf(frame.killerName, sizeof(frame.killerName), "%s", killLine[1].c_str());
        snprintf(frame.victimName, sizeof(frame.victimName), "%s", killLine[2].c_str());
        snprintf(frame.killLineRight, sizeof(frame.killLineRight), "%s", killLine[3].c_str());
        if (!row.hasPlayer) {
            frame.history.Clear();
            tracker.Clear();
            frame.shots.Clear();
            steamId = 0;
            HudPublishPanelFrame(frame);
            return;
        }
        if (row.steamId != steamId || row.pawn != pawn) {
            frame.history.Clear();
            tracker.Clear();
            steamId = row.steamId;
            pawn = row.pawn;
            panelTick = -1;
        }

        HudPanelReading reading;
        reading.tick = row.tick;
        reading.speed = row.speed;
        reading.showsThreshold = row.showsThreshold;
        reading.maxSpeed = row.maxSpeed;
        reading.threshold = row.threshold;
        reading.isScoped = row.isScoped;
        reading.weaponClassName = row.weaponClass.c_str();
        reading.buttons = row.buttons;
        reading.hasButtons = row.hasButtons;
        reading.isOnGround = row.isOnGround;
        reading.isHit = row.isHit;
        reading.hitPunchMs = hitPunchMs >= 0 ? hitPunchMs : row.hitPunchMs;
        reading.hitImpactBack = row.hitImpactBack;
        reading.velocityModifier = row.velocityModifier;
        HudShowReading(reading, &panelTick, &frame);
        frame.latencyTicks = row.latencyTicks;
        HudShotGame game = punch;
        game.hitsEnemy = row.hitsEnemy;
        if (!connected.empty()) {
            game.hitsEnemy = std::find(connected.begin(), connected.end(), row.tick) != connected.end() ? 1 : 0;
        }
        bool hasGame = hasPunch || game.hitsEnemy >= 0;
        tracker.Update(row.tick, row.speed, row.threshold, frame.showsThreshold, row.isOnGround, row.shots,
                       {frame.showsThreshold, row.threshold}, row.isHit, {}, hasGame ? &game : nullptr);
        frame.shots = tracker;
        frame.tickInterval = kHudDefaultTickInterval;
        HudPublishPanelFrame(frame);
    }

    // Mirrors hud_state.cpp's tick clock.
    void Frame(double now) {
        if (lastTick < 0) {
            return;
        }
        frame.tickFraction = tickClock.Update(lastTick, isPaused, timescale, now, kHudDefaultTickInterval);
        HudPublishPanelFrame(frame);
    }
};

struct Renderer {
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    ID3D11Texture2D* target = nullptr;
    ID3D11RenderTargetView* targetView = nullptr;
    ID3D11Texture2D* staging = nullptr;
    ID3D11ShaderResourceView* backdrop = nullptr;
    int width = 0;
    int height = 0;

    bool Create(int w, int h) {
        width = w;
        height = h;
        D3D_FEATURE_LEVEL level;
        HRESULT result = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                                           &device, &level, &context);
        if (FAILED(result)) {
            result = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                                       &device, &level, &context);
        }
        if (FAILED(result)) {
            fprintf(stderr, "No Direct3D 11 device\n");
            return false;
        }

        D3D11_TEXTURE2D_DESC description = {};
        description.Width = w;
        description.Height = h;
        description.MipLevels = 1;
        description.ArraySize = 1;
        description.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        description.SampleDesc.Count = 1;
        description.Usage = D3D11_USAGE_DEFAULT;
        description.BindFlags = D3D11_BIND_RENDER_TARGET;
        if (FAILED(device->CreateTexture2D(&description, nullptr, &target)) ||
            FAILED(device->CreateRenderTargetView(target, nullptr, &targetView))) {
            return false;
        }
        description.Usage = D3D11_USAGE_STAGING;
        description.BindFlags = 0;
        description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        return SUCCEEDED(device->CreateTexture2D(&description, nullptr, &staging));
    }

    bool LoadBackdrop(const wchar_t* path) {
        IWICImagingFactory* factory = nullptr;
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) {
            return false;
        }
        IWICBitmapDecoder* decoder = nullptr;
        IWICBitmapFrameDecode* source = nullptr;
        IWICFormatConverter* converter = nullptr;
        bool ok = SUCCEEDED(factory->CreateDecoderFromFilename(path, nullptr, GENERIC_READ,
                                                               WICDecodeMetadataCacheOnLoad, &decoder)) &&
                  SUCCEEDED(decoder->GetFrame(0, &source)) && SUCCEEDED(factory->CreateFormatConverter(&converter)) &&
                  SUCCEEDED(converter->Initialize(source, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone,
                                                  nullptr, 0.0, WICBitmapPaletteTypeCustom));
        UINT w = 0, h = 0;
        std::vector<uint8_t> pixels;
        if (ok) {
            converter->GetSize(&w, &h);
            pixels.resize((size_t)w * h * 4);
            ok = SUCCEEDED(converter->CopyPixels(nullptr, w * 4, (UINT)pixels.size(), pixels.data()));
        }
        if (converter) converter->Release();
        if (source) source->Release();
        if (decoder) decoder->Release();
        factory->Release();
        if (!ok) {
            return false;
        }

        D3D11_TEXTURE2D_DESC description = {};
        description.Width = w;
        description.Height = h;
        description.MipLevels = 1;
        description.ArraySize = 1;
        description.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        description.SampleDesc.Count = 1;
        description.Usage = D3D11_USAGE_DEFAULT;
        description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA data = {pixels.data(), w * 4, 0};
        ID3D11Texture2D* texture = nullptr;
        if (FAILED(device->CreateTexture2D(&description, &data, &texture))) {
            return false;
        }
        bool created = SUCCEEDED(device->CreateShaderResourceView(texture, nullptr, &backdrop));
        texture->Release();
        return created;
    }

    bool Save(const std::wstring& path, int x0, int y0, int x1, int y1) {
        x0 = x0 < 0 ? 0 : x0;
        y0 = y0 < 0 ? 0 : y0;
        x1 = x1 > width ? width : x1;
        y1 = y1 > height ? height : y1;
        int w = x1 - x0;
        int h = y1 - y0;
        context->CopyResource(staging, target);
        D3D11_MAPPED_SUBRESOURCE mapped;
        if (FAILED(context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) {
            return false;
        }
        std::vector<uint8_t> pixels((size_t)w * h * 4);
        for (int y = 0; y < h; y++) {
            const uint8_t* line = (const uint8_t*)mapped.pData + (size_t)(y0 + y) * mapped.RowPitch + (size_t)x0 * 4;
            for (int x = 0; x < w; x++) {
                uint8_t* out = &pixels[((size_t)y * w + x) * 4];
                out[0] = line[x * 4 + 2];
                out[1] = line[x * 4 + 1];
                out[2] = line[x * 4 + 0];
                out[3] = 255;
            }
        }
        context->Unmap(staging, 0);

        IWICImagingFactory* factory = nullptr;
        IWICStream* stream = nullptr;
        IWICBitmapEncoder* encoder = nullptr;
        IWICBitmapFrameEncode* frame = nullptr;
        WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
        bool ok = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                             IID_PPV_ARGS(&factory))) &&
                  SUCCEEDED(factory->CreateStream(&stream)) &&
                  SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
                  SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) &&
                  SUCCEEDED(encoder->Initialize(stream, WICBitmapEncoderNoCache)) &&
                  SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) &&
                  SUCCEEDED(frame->SetSize(w, h)) && SUCCEEDED(frame->SetPixelFormat(&format)) &&
                  format == GUID_WICPixelFormat32bppBGRA &&
                  SUCCEEDED(frame->WritePixels(h, w * 4, (UINT)pixels.size(), pixels.data())) &&
                  SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
        if (frame) frame->Release();
        if (encoder) encoder->Release();
        if (stream) stream->Release();
        if (factory) factory->Release();
        return ok;
    }
};

std::wstring Wide(const std::string& text) {
    int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    std::wstring wide(size > 0 ? size - 1 : 0, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, &wide[0], size);
    return wide;
}

void SetSampleRun(SessionView* session, int stage) {
    const EventLine lines[] = {
        {kEventStep, "cs-demo-ui 1.14.0"},
        {kEventInstalled, "Added the HUD until the game closes."},
        {kEventHistoryReading, "Reading the whole demo while CS2 starts."},
        {kEventRunning, "CS2 is running."},
        {kEventHud, "The HUD is running in CS2."},
        {kEventHistoryReady, "Read the whole demo in 14 s: after a seek, the graph shows the seconds before it."},
        {kEventClosed, "CS2 closed. Removing the HUD."},
        {kEventRecordings, "Saved the startmovie recording to C:\\Users\\you\\Videos\\cs-demo-ui: clip."},
        {kEventClean, "CS2 is back to normal."},
        {kEventSummary, "Your first shots in this demo (each burst's first, warmup left out):"},
        {kEventSummary,
         "  46 first shots: 31 accurate (67%), 11 too early (median 62 ms), 4 kept moving, 0 in the air"},
        {kEventPractise,
         "  One thing to practise: 9 of your 15 moving first shots went mid counter-strafe, a median 47 ms too "
         "early. Wait a moment longer before you fire."},
        {kEventBreakdown, "11 too early (median 62 ms), 4 kept moving, 0 in the air"},
        {kEventPooled, "  Your last 5 other demos together: 58% accurate of 212 first shots."},
        {kEventScore, "31 46 0 123 212 5 your"},
    };
    int count = stage < (int)(sizeof(lines) / sizeof(lines[0])) ? stage : (int)(sizeof(lines) / sizeof(lines[0]));
    for (int i = 0; i < count; i++) {
        session->Apply(lines[i]);
    }
}

// Each of cs-demo-ui.exe's states with sample event lines, for the look without CS2.
int RenderWindowStates(const std::string& folder, float scale) {
    int width = (int)(kWindowWidthDips * scale + 0.5f);
    int height = (int)(kWindowHeightDips * scale + 0.5f);
    Renderer renderer;
    if (!renderer.Create(width, height)) {
        return 1;
    }
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    SetUpWindowFonts();
    SetUpWindowStyle(scale);
    ImGui_ImplDX11_Init(renderer.device, renderer.context);
    io.DisplaySize = ImVec2((float)width, (float)height);
    CreateDirectoryA(folder.c_str(), nullptr);

    WindowUi ui;
    ui.checks = {true, true, false};
    ui.recent = {{"g2-vs-natus-vincere-m1-mirage.dem", "Mirage  \xC2\xB7  today"},
                 {"natus-vincere-vs-falcons-m2-mirage.dem", "Mirage  \xC2\xB7  5 Dec"},
                 {"natus-vincere-vs-falcons-m1-ancient.dem", "Ancient  \xC2\xB7  5 Dec"}};
    SessionView session;
    auto save = [&](const char* name) {
        for (int i = 0; i < 4; i++) {
            io.DeltaTime = 1.f / 60.f;
            ImGui_ImplDX11_NewFrame();
            ImGui::NewFrame();
            DrawWindowUi(&ui);
            ImGui::Render();
            const float ground[4] = {14.f / 255.f, 16.f / 255.f, 19.f / 255.f, 1.f};
            renderer.context->OMSetRenderTargets(1, &renderer.targetView, nullptr);
            D3D11_VIEWPORT viewport = {0.f, 0.f, (float)width, (float)height, 0.f, 1.f};
            renderer.context->RSSetViewports(1, &viewport);
            renderer.context->ClearRenderTargetView(renderer.targetView, ground);
            ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        }
        std::string path = folder + "\\window-" + name + ".png";
        bool ok = renderer.Save(Wide(path), 0, 0, width, height);
        printf("%s %s\n", ok ? "saved" : "FAILED", path.c_str());
    };

    save("ready");

    ui.phase = WindowPhase::Busy;
    ui.session = &session;
    ui.demoName = "g2-vs-natus-vincere-m1-mirage.dem";
    ui.mapName = "Mirage";
    session.Apply({kEventWait, "Steam isn't running. Start Steam first."});
    save("waiting");

    session = SessionView();
    SetSampleRun(&session, 5);
    save("watching");

    ui.isDetailsOpen = true;
    save("details");
    ui.isDetailsOpen = false;

    session = SessionView();
    SetSampleRun(&session, 100);
    session.Finish(0);
    ui.phase = WindowPhase::Done;
    save("done");

    session = SessionView();
    session.Apply({kEventRefused, "Not starting: FACEIT is running. Close it first: its anti-cheat blocks the HUD."});
    session.Finish(1);
    save("refused");

    session = SessionView();
    SetSampleRun(&session, 7);
    session.Apply({kEventQuestion, "CS2 is still open, so the HUD can't be removed. Close CS2?"});
    ui.phase = WindowPhase::Busy;
    save("question");

    ImGui_ImplDX11_Shutdown();
    ImGui::DestroyContext();
    return 0;
}

struct Shot {
    int tick;
    std::string path;
    bool isDone = false;
};

}  // namespace

int main(int argc, char** argv) {
    if (argc >= 3 && std::string(argv[1]) == "--window-states") {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        return RenderWindowStates(argv[2], argc >= 4 ? (float)atof(argv[3]) : 1.f);
    }
    std::string game;
    std::string csv;
    std::string backdropPath;
    int width = 1920;
    int height = 1080;
    bool isCropped = false;
    bool isHovered = false;
    float scale = 1.f;
    float fractionX = 0.98f;
    float fractionY = 0.5f;
    float fps = 30.f;
    float playbackScale = 1.f;
    float settle = 1.f;
    int bench = 0;
    std::vector<Shot> shots;
    int framesFrom = -1, framesTo = -1;
    std::string framesDir;
    std::string noPlayerPath;
    bool isInputHidden = false;
    bool showsControls = false;
    bool isMenuOpen = false;
    float cursorX = -1.f, cursorY = -1.f;
    HudControl activeControl = HudControl::None;
    bool isKeysPlaced = false;
    bool isKeysHovered = false;
    float keysFractionX = 0.98f, keysFractionY = 0.7f;
    HudSteps steps[kHudStepModeCount];
    bool hasPunchGame = false;
    HudShotGame punchGame;
    bool isKillSteps = true;
    bool hasKillLine = false;
    std::string killLine[4];
    bool isVictimView = false;
    bool isButtonsPlaced = false;
    bool isButtonsHovered = false;
    float buttonsFractionX = 0.98f, buttonsFractionY = 0.3f;
    float graphZoom = 1.f;
    std::vector<int> connectedTicks;
    int hitPunchMs = -1;
    bool isControlPlaced = false;
    bool isControlHovered = false;
    float controlFractionX = 0.5f, controlFractionY = 0.8f;
    bool isControlPaused = false;
    float controlTimeScale = 1.f;
    bool isXrayOn = true;
    bool isKillerPovReady = true;
    std::string homeName;

    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (arg == "--game")
            game = next();
        else if (arg == "--csv")
            csv = next();
        else if (arg == "--backdrop")
            backdropPath = next();
        else if (arg == "--size")
            sscanf_s(next().c_str(), "%dx%d", &width, &height);
        else if (arg == "--crop")
            isCropped = true;
        else if (arg == "--hover")
            isHovered = true;
        else if (arg == "--scale")
            scale = (float)atof(next().c_str());
        else if (arg == "--pos")
            sscanf_s(next().c_str(), "%f,%f", &fractionX, &fractionY);
        else if (arg == "--fps")
            fps = (float)atof(next().c_str());
        else if (arg == "--timescale")
            playbackScale = (float)atof(next().c_str());
        else if (arg == "--settle")
            settle = (float)atof(next().c_str());
        else if (arg == "--bench")
            bench = atoi(next().c_str());
        else if (arg == "--no-player")
            noPlayerPath = next();
        else if (arg == "--no-input")
            isInputHidden = true;
        else if (arg == "--graph-seconds")
            HudSetGraphSeconds((float)atof(next().c_str()));
        else if (arg == "--zoom")
            graphZoom = (float)atof(next().c_str());
        else if (arg == "--hit-punch")
            hitPunchMs = atoi(next().c_str());
        else if (arg == "--connected") {
            std::stringstream list(next());
            std::string tick;
            while (std::getline(list, tick, ',')) {
                connectedTicks.push_back(atoi(tick.c_str()));
            }
        } else if (arg == "--controls")
            showsControls = true;
        else if (arg == "--keys-pos") {
            isKeysPlaced = true;
            sscanf_s(next().c_str(), "%f,%f", &keysFractionX, &keysFractionY);
        } else if (arg == "--keys-hover")
            isKeysHovered = true;
        else if (arg == "--buttons-pos") {
            isButtonsPlaced = true;
            sscanf_s(next().c_str(), "%f,%f", &buttonsFractionX, &buttonsFractionY);
        } else if (arg == "--buttons-hover")
            isButtonsHovered = true;
        else if (arg == "--control-pos") {
            isControlPlaced = true;
            sscanf_s(next().c_str(), "%f,%f", &controlFractionX, &controlFractionY);
        } else if (arg == "--control-hover")
            isControlHovered = true;
        else if (arg == "--control-paused")
            isControlPaused = true;
        else if (arg == "--control-timescale")
            controlTimeScale = (float)atof(next().c_str());
        else if (arg == "--xray")
            isXrayOn = next() != "off";
        else if (arg == "--killer-pov")
            isKillerPovReady = next() != "off";
        else if (arg == "--killer-pov-back")
            homeName = next();
        else if (arg == "--cursor") {
            showsControls = true;
            sscanf_s(next().c_str(), "%f,%f", &cursorX, &cursorY);
        } else if (arg == "--active") {
            std::string name = next();
            for (int control = 1; control < kHudControlCount; control++) {
                if (name == HudControlName((HudControl)control)) activeControl = (HudControl)control;
            }
        } else if (arg == "--steps") {
            std::string value = next();
            HudStepMode mode = value == "kills"       ? HudStepMode::Kills
                               : value == "deaths"    ? HudStepMode::Deaths
                               : value == "bad-shots" ? HudStepMode::BadShots
                                                      : HudStepMode::Duels;
            isKillSteps = mode != HudStepMode::BadShots;
            HudSetStepMode(mode);
        } else if (arg == "--kill-line") {
            std::string value = next();
            for (int part = 0; part < 4; part++) {
                size_t bar = value.find('|');
                killLine[part] = value.substr(0, bar);
                value = bar == std::string::npos ? "" : value.substr(bar + 1);
                for (size_t at = killLine[part].find(" . "); at != std::string::npos;
                     at = killLine[part].find(" . ", at)) {
                    killLine[part].replace(at, 3, " \xC2\xB7 ");
                }
            }
            hasKillLine = true;
        } else if (arg == "--victim-view")
            isVictimView = true;
        else if (arg == "--menu") {
            showsControls = true;
            isMenuOpen = true;
        } else if (arg == "--bad-shots") {
            std::string value = next();
            int position = 0, count = 0;
            for (HudSteps& mode : steps) {
                if (value == "waiting") {
                    mode.state = HudStepsState::NotReady;
                } else if (sscanf_s(value.c_str(), "%d/%d", &position, &count) == 2) {
                    mode = PreviewSteps(position, count);
                }
            }
        } else if (arg == "--step-counts") {
            std::stringstream list(next());
            std::string item;
            for (int shown = 0; shown < kHudStepModeCount && std::getline(list, item, ','); shown++) {
                int position = 0, count = 0;
                if (sscanf_s(item.c_str(), "%d/%d", &position, &count) == 2) {
                    steps[(int)kHudStepModeOrder[shown]] = PreviewSteps(position, count);
                }
            }
        } else if (arg == "--punch") {
            float degrees = 0.f, shotMs = 0.f, cleanMs = 0.f, goneMs = 0.f;
            if (sscanf_s(next().c_str(), "%f,%f,%f,%f", &degrees, &shotMs, &cleanMs, &goneMs) == 4) {
                punchGame.hasPunch = punchGame.isPunched = punchGame.hasPunchTimes = true;
                punchGame.punchDegrees = degrees;
                punchGame.punchShotTicks = (float)(shotMs / kHudPunchTickMs);
                punchGame.punchCleanTicks = (float)(cleanMs / kHudPunchTickMs);
                punchGame.punchGoneTicks = (float)(goneMs / kHudPunchTickMs);
                hasPunchGame = true;
            }
        } else if (arg == "--at") {
            Shot shot;
            shot.tick = atoi(next().c_str());
            shot.path = next();
            shots.push_back(shot);
        } else if (arg == "--frames") {
            framesFrom = atoi(next().c_str());
            framesTo = atoi(next().c_str());
            framesDir = next();
        } else {
            int toggle = 0;
            while (toggle < kHudToggleCount && arg != kHudToggles[toggle].previewFlag) {
                toggle++;
            }
            if (toggle == kHudToggleCount) {
                fprintf(stderr, "Unknown argument %s\n", arg.c_str());
                return 2;
            }
            std::string value = next();
            HudSetOn((HudToggle)toggle, kHudToggles[toggle].isOnByDefault ? value != "off" : value == "on");
        }
    }
    if (game.empty() || (csv.empty() && noPlayerPath.empty())) {
        fprintf(stderr, "usage: hud_preview --game <cs2>\\game --csv run.csv [--at TICK out.png]... (see source)\n");
        return 2;
    }

    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    std::vector<Row> rows;
    if (!csv.empty() && !ReadCsv(csv.c_str(), &rows)) {
        return 1;
    }

    Renderer renderer;
    if (!renderer.Create(width, height)) {
        return 1;
    }
    if (!backdropPath.empty() && !renderer.LoadBackdrop(Wide(backdropPath).c_str())) {
        fprintf(stderr, "Can't read %s\n", backdropPath.c_str());
        return 1;
    }

    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    if (!LoadOverlayFont(game.c_str())) {
        fprintf(stderr, "Game fonts not found under %s\n", game.c_str());
    }
    HudLoadFonts(game.c_str());
    ImGui::StyleColorsDark();
    ImGui_ImplDX11_Init(renderer.device, renderer.context);
    io.DisplaySize = ImVec2((float)width, (float)height);

    HudPanelLayout layout = {};
    HudKeysPanelLayout keysLayout = {};
    HudButtonsPanelLayout buttonsLayout = {};
    HudControlPanelLayout controlLayout = {};
    auto renderFrame = [&](float dt) {
        io.DeltaTime = dt > 0.f ? dt : 1.f / 60.f;
        ImGui_ImplDX11_NewFrame();
        ImGui::NewFrame();
        if (renderer.backdrop != nullptr) {
            ImGui::GetBackgroundDrawList()->AddImage((ImTextureID)(intptr_t)renderer.backdrop, ImVec2(0, 0),
                                                     io.DisplaySize);
        }
        HudPanelStyle style = {fractionX, fractionY, isHovered, 0.63f, scale};
        style.showsControls = showsControls;
        style.isMenuOpen = isMenuOpen;
        style.hasCursor = cursorX >= 0.f;
        style.cursorX = cursorX;
        style.cursorY = cursorY;
        style.activeControl = activeControl;
        style.graphZoom = graphZoom;
        layout = DrawHudPanel(style, io.DisplaySize);
        HudButtonsPanelStyle buttonsStyle = {
            buttonsFractionX, buttonsFractionY, !isButtonsPlaced, isButtonsHovered, 0.63f, scale};
        buttonsStyle.showsControls = showsControls;
        buttonsStyle.hasCursor = cursorX >= 0.f;
        buttonsStyle.cursorX = cursorX;
        buttonsStyle.cursorY = cursorY;
        buttonsStyle.activeControl = activeControl;
        bool isControlPanelOut = HudIsOn(HudToggle::ControlPanel);
        buttonsLayout =
            isControlPanelOut ? HudButtonsPanelLayout() : DrawHudButtonsPanel(buttonsStyle, layout, io.DisplaySize);
        controlLayout = HudControlPanelLayout();
        if (isControlPanelOut) {
            HudControlPanelStyle controlStyle = {
                controlFractionX, controlFractionY, isControlPlaced, isControlHovered, 0.63f, scale};
            controlStyle.hasCursor = cursorX >= 0.f;
            controlStyle.cursorX = cursorX;
            controlStyle.cursorY = cursorY;
            controlStyle.activeControl = activeControl;
            controlStyle.isPaused = isControlPaused;
            controlStyle.timeScale = controlTimeScale;
            controlStyle.isXrayOn = isXrayOn;
            controlLayout = DrawHudControlPanel(controlStyle, io.DisplaySize);
        }
        HudKeysPanelStyle keysStyle = {keysFractionX, keysFractionY, !isKeysPlaced, isKeysHovered, scale};
        keysLayout = DrawHudKeysPanel(keysStyle, layout, io.DisplaySize);
        DrawHudPanelMenu(style, layout);
        ImGui::Render();
        const float clear[4] = {0.09f, 0.10f, 0.12f, 1.f};
        renderer.context->OMSetRenderTargets(1, &renderer.targetView, nullptr);
        D3D11_VIEWPORT viewport = {0.f, 0.f, (float)width, (float)height, 0.f, 1.f};
        renderer.context->RSSetViewports(1, &viewport);
        renderer.context->ClearRenderTargetView(renderer.targetView, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    };
    auto save = [&](const std::string& path) {
        int margin = 28;
        float x0 = layout.position.x, y0 = layout.position.y;
        float x1 = layout.position.x + layout.size.x, y1 = layout.position.y + layout.size.y;
        ImVec2 buttonsSize = buttonsLayout.isDrawn ? buttonsLayout.size : ImVec2();
        ImVec2 controlSize = controlLayout.isDrawn ? controlLayout.size : ImVec2();
        ImVec2 others[3][2] = {{keysLayout.position, keysLayout.size},
                               {buttonsLayout.position, buttonsSize},
                               {controlLayout.position, controlSize}};
        for (const auto& other : others) {
            if (other[1].x > 0.f) {
                x0 = (std::min)(x0, other[0].x);
                y0 = (std::min)(y0, other[0].y);
                x1 = (std::max)(x1, other[0].x + other[1].x);
                y1 = (std::max)(y1, other[0].y + other[1].y);
            }
        }
        int cropLeft = (std::max)(0, (int)x0 - margin), cropTop = (std::max)(0, (int)y0 - margin);
        int cropRight = (std::min)(width, (int)x1 + margin), cropBottom = (std::min)(height, (int)y1 + margin);
        bool ok = isCropped ? renderer.Save(Wide(path), cropLeft, cropTop, cropRight, cropBottom)
                            : renderer.Save(Wide(path), 0, 0, width, height);
        printf("%s %s\n", ok ? "saved" : "FAILED", path.c_str());
    };

    // ImGui builds the font atlas on the first frames.
    for (int i = 0; i < 3; i++) {
        renderFrame(1.f / 60.f);
    }

    if (!noPlayerPath.empty()) {
        HudPanelFrame empty;
        HudPublishPanelFrame(empty);
        for (int i = 0; i < 60; i++) {
            renderFrame(1.f / 60.f);
        }
        save(noPlayerPath);
    }

    Publisher publisher;
    publisher.isInputHidden = isInputHidden;
    for (int mode = 0; mode < kHudStepModeCount; mode++) {
        publisher.steps[mode] = steps[mode];
    }
    publisher.hasPunch = hasPunchGame;
    publisher.punch = punchGame;
    publisher.connected = connectedTicks;
    publisher.hitPunchMs = hitPunchMs;
    publisher.isKillSteps = isKillSteps;
    publisher.hasKillLine = hasKillLine;
    publisher.isVictimView = isVictimView;
    publisher.isKillerPovReady = isKillerPovReady;
    publisher.homeName = homeName;
    for (int part = 0; part < 4; part++) {
        publisher.killLine[part] = killLine[part];
    }
    size_t next = 0;
    double clock = 0.0;
    double step = 1.0 / fps;
    int frameIndex = 0;
    int lastTick = -1;
    if (!framesDir.empty()) {
        CreateDirectoryA(framesDir.c_str(), nullptr);
    }
    int firstWanted = framesFrom;
    for (const Shot& shot : shots) {
        firstWanted = firstWanted < 0 || shot.tick < firstWanted ? shot.tick : firstWanted;
    }
    constexpr int kWarmUpTicks = 256;
    int warmFrom = firstWanted - kWarmUpTicks;

    while (next < rows.size() && rows[next].tick < warmFrom) {
        publisher.Apply(rows[next]);
        lastTick = rows[next].tick;
        clock = rows[next].time;
        next++;
    }
    while (next < rows.size()) {
        clock += step * playbackScale;
        while (next < rows.size() && rows[next].time <= clock) {
            publisher.Apply(rows[next]);
            lastTick = rows[next].tick;
            next++;
        }
        publisher.Frame(clock);
        renderFrame((float)step);

        if (framesFrom >= 0 && lastTick >= framesFrom && lastTick <= framesTo) {
            char name[64];
            snprintf(name, sizeof(name), "\\frame-%04d.png", frameIndex++);
            save(framesDir + name);
        }
        for (Shot& shot : shots) {
            if (!shot.isDone && lastTick >= shot.tick) {
                for (int i = 0; i < (int)(settle * fps); i++) {
                    renderFrame((float)step);
                }
                save(shot.path);
                shot.isDone = true;
            }
        }
        bool isFinished = (framesTo < 0 || lastTick > framesTo);
        for (const Shot& shot : shots) {
            isFinished = isFinished && shot.isDone;
        }
        if (isFinished) {
            break;
        }
    }

    if (bench > 0) {
        HudPanelStyle style = {fractionX, fractionY, isHovered, 0.63f, scale};
        style.showsControls = showsControls;
        style.isMenuOpen = isMenuOpen;
        style.hasCursor = cursorX >= 0.f;
        style.cursorX = cursorX;
        style.cursorY = cursorY;
        style.activeControl = activeControl;
        double total = 0.0, worst = 0.0;
        for (int i = 0; i < bench; i++) {
            io.DeltaTime = 1.f / 144.f;
            ImGui_ImplDX11_NewFrame();
            ImGui::NewFrame();
            auto start = std::chrono::steady_clock::now();
            DrawHudPanel(style, io.DisplaySize);
            double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
            ImGui::EndFrame();
            total += us;
            worst = us > worst ? us : worst;
        }
        ImGui::NewFrame();
        DrawHudPanel(style, io.DisplaySize);
        ImGui::Render();
        printf("bench: %d frames, %.1f us average, %.1f us max, %d vertices, %d indices\n", bench, total / bench, worst,
               ImGui::GetDrawData()->TotalVtxCount, ImGui::GetDrawData()->TotalIdxCount);
    }

    ImGui_ImplDX11_Shutdown();
    ImGui::DestroyContext();
    return 0;
}
