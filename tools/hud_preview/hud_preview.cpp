// hud_preview.exe: draws the HUD panel offscreen with the plugin's own drawing code, from a run logged with HUD_CSV=1,
// and saves PNG files. For working on the panel's looks without starting CS2, and for before/after pictures.
//
//   hud_preview --game C:\...\cs2-test\game --csv run.csv [--backdrop shot.png] [--size 1920x1080] [--crop]
//               [--at TICK out.png]... [--frames FROM TO dir] [--fps 30] [--timescale 1] [--settle 1]
//               [--hover] [--scale 1] [--pos 0.98,0.5] [--bench N] [--no-player out.png] [--no-input]
//               [--keyboard on|off] [--lanes on|off] [--graph-seconds 2..10] [--zoom Z] [--controls] [--cursor X,Y]
//               [--active replay_back|replay_forward_10|...|lanes_toggle|info_toggle|graph_resize|next_bad_shot]
//               [--keys-pos X,Y] [--keys-hover] [--bad-shots POS/COUNT|waiting] [--punch DEG,SHOT,CLEAN,GONE]
//               [--steps kills|bad-shots] [--kill-line "LEFT|KILLER|VICTIM|RIGHT"] [--victim-view] [--menu]
//               [--replay-buttons on|off] [--hit-marks on|off] [--punch-line on|off] [--shot-details on|off]
//               [--weapon-line on|off] [--speed-readout on|off] [--limit-distance on|off] [--tagged on|off]
//               [--time-axis on|off] [--shot-verdict on|off] [--punch-strip on|off] [--shot-info on|off]
//               [--kills-of-player on|off] [--buttons-pos X,Y] [--buttons-hover] [--connected TICK,TICK...]
//               [--kill-sheet ready|writing|written|appdata|there|failed|off] [--hit-punch MS]
//
// --zoom zooms the graph Z times, as the mouse wheel over it does (from the first frame; the panel eases to it).
// A shot that hurt an enemy is drawn green by the log's shot_hits_enemy; --connected marks those ticks' shots instead,
// for logs from before that column. A hit's "+26 ms" comes from the log's hit_punch_ms; --hit-punch gives every hit
// that time instead, for logs from before that column.
// --steps kills makes the steps kills (hud_kills.h; --bad-shots gives their POS/COUNT), --kill-line draws a kill landed
// on with --controls, --menu opens the menu (≡). The on|off settings are the menu's; --kill-sheet is the menu's Write
// kill sheet row (off: greyed out, as without the launcher's path).
//
// --controls draws the panel as it is while the cursor is out (its replay buttons, KEYS toggle and grip); --cursor
// puts the cursor at that display pixel too, to see what hovering does (over a shot: its burst in the shot row);
// --active draws that control pressed. --bad-shots draws the bad-shot steps as the plugin would with a history file:
// "4/17", or dim while it isn't indexed or lined up yet (waiting). --punch draws every shot as punched (Rule P,
// hud_game_shot.h) by DEG degrees, fired SHOT ms after the hit, clean at CLEAN ms and gone at GONE: the log has no
// FireBullets records.
// The keys panel is docked under the main panel unless --keys-pos gives it a place (its right middle point, as
// fractions of the display, like --pos); --keys-hover draws its hover outline. The buttons panel (replay, steps, kill
// line) sits on top of the main panel unless --buttons-pos places its row; --buttons-hover outlines it. --crop takes
// all three panels.
//
// The CSV rows go through the same steps as hud_state.cpp's PublishPanel (history, shot tracker, seeks), at the wall
// time they were logged (ticks / 64 / timescale), so the panel sees the same sequence of frames it would in game.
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

// The plugin's log, to the console.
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
    double time = 0.0;  // seconds since the first row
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
    int isOnGround = 1;  // -1 unknown
    int shots = 0;
    bool isHit = false;            // the HUD marked a hit on this tick (hud_hits.h), when the log has it
    int hitPunchMs = -1;           // that hit's aim punch time (hit_punch_ms), -1 unknown
    int hitsEnemy = -1;            // the shots on this tick hurt an enemy (shot_hits_enemy), -1 unknown
    float velocityModifier = 1.f;  // TAGGED's modifier (shown_modifier, else velocity_modifier), when the log has it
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
            // A frame on the same tick (or a seek): about one frame of the test copy (37 fps).
            time += (ticks > 0 && ticks <= kHudMaxTickJump && !isPaused) ? ticks / 64.0 / timescale : 1.0 / 37.0;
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
        if (column.find("shot_hits_enemy") != column.end() && !get("shot_hits_enemy").empty()) {
            row.hitsEnemy = atoi(get("shot_hits_enemy").c_str());
        }
        // TAGGED's modifier as the panel showed it; older logs have the reading alone, a few ticks ahead with TrueView.
        const char* modifier = column.find("shown_modifier") != column.end() ? "shown_modifier" : "velocity_modifier";
        if (column.find(modifier) != column.end() && !get(modifier).empty()) {
            row.velocityModifier = (float)atof(get(modifier).c_str());
        }
        rows->push_back(row);
    }
    return !rows->empty();
}

// hud_state.cpp's HandleSeek and PublishPanel, on logged values.
struct Publisher {
    bool isInputHidden = false;  // --no-input: as if the demo had no key data
    // --bad-shots: the bad-shot steps' state (the plugin's comes from the history file, hud_review.cpp).
    HudBadShotState badShotState = HudBadShotState::NoFile;
    int badShotPosition = 0;
    int badShotCount = 0;
    bool hasPunch = false;  // --punch
    HudShotGame punch;
    std::vector<int> connected;  // --connected: these ticks' shots hurt an enemy, whatever the log says
    int hitPunchMs = -1;         // --hit-punch: every hit's aim punch time, whatever the log says; -1 the log's
    // --steps kills, --kill-line, --victim-view: the kill steps and a kill landed on (hud_kills.h).
    bool isKillSteps = false;
    bool hasKillLine = false;
    std::string killLine[4];  // left, killer, victim, right
    bool isVictimView = false;
    HudKillSheetState killSheet = HudKillSheetState::Unavailable;  // --kill-sheet
    HudPanelFrame frame;
    HudShotTracker tracker;
    int lastTick = -1;
    int panelTick = -1;  // the tick shown last (HudShowReading)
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
        frame.badShotState = badShotState;
        frame.badShotPosition = badShotPosition;
        frame.badShotCount = badShotCount;
        frame.hasPreviousBadShot = badShotPosition > 1 || (badShotPosition == 1 && badShotCount > 0);
        frame.hasNextBadShot = badShotPosition < badShotCount;
        frame.isKillSteps = isKillSteps;
        frame.hasKillLine = hasKillLine;
        frame.isVictimView = isVictimView;
        frame.killSheet = killSheet;
        snprintf(frame.killLineLeft, sizeof(frame.killLineLeft), "%s", killLine[0].c_str());
        snprintf(frame.killKiller, sizeof(frame.killKiller), "%s", killLine[1].c_str());
        snprintf(frame.killVictim, sizeof(frame.killVictim), "%s", killLine[2].c_str());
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
        reading.velocityModifier = row.velocityModifier;
        HudShowReading(reading, &panelTick, &frame);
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

    // hud_state.cpp's tick clock, once per drawn frame; now: seconds of wall time, as the rows' time.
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

    // Saves the region [x0, x1) x [y0, y1) of the last frame.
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
                // RGBA to BGRA, opaque.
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

struct Shot {
    int tick;
    std::string path;
    bool isDone = false;
};

}  // namespace

int main(int argc, char** argv) {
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
    bool isMouseUsable = false;
    bool isMenuOpen = false;
    float cursorX = -1.f, cursorY = -1.f;
    HudControl activeControl = HudControl::None;
    bool isKeysPlaced = false;
    bool isKeysHovered = false;
    float keysFractionX = 0.98f, keysFractionY = 0.7f;
    HudBadShotState badShotState = HudBadShotState::NoFile;
    int badShotPosition = 0, badShotCount = 0;
    bool hasPunchGame = false;
    HudShotGame punchGame;
    bool isKillSteps = false;
    bool hasKillLine = false;
    std::string killLine[4];
    bool isVictimView = false;
    bool isButtonsPlaced = false;
    bool isButtonsHovered = false;
    float buttonsFractionX = 0.98f, buttonsFractionY = 0.3f;
    float graphZoom = 1.f;
    std::vector<int> connectedTicks;
    int hitPunchMs = -1;
    HudKillSheetState killSheet = HudKillSheetState::Unavailable;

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
            isMouseUsable = true;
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
        else if (arg == "--kill-sheet") {
            std::string value = next();
            killSheet = value == "ready"     ? HudKillSheetState::Ready
                        : value == "writing" ? HudKillSheetState::Writing
                        : value == "written" ? HudKillSheetState::Written
                        : value == "appdata" ? HudKillSheetState::WrittenToAppData
                        : value == "there"   ? HudKillSheetState::AlreadyThere
                        : value == "failed"  ? HudKillSheetState::Failed
                                             : HudKillSheetState::Unavailable;
        } else if (arg == "--cursor") {
            isMouseUsable = true;
            sscanf_s(next().c_str(), "%f,%f", &cursorX, &cursorY);
        } else if (arg == "--active") {
            std::string name = next();
            for (int control = 1; control < kHudControlCount; control++) {
                if (name == HudControlName((HudControl)control)) activeControl = (HudControl)control;
            }
        } else if (arg == "--steps") {
            isKillSteps = next() == "kills";
            HudSetStepMode(isKillSteps ? HudStepMode::Kills : HudStepMode::BadShots);
        } else if (arg == "--kill-line") {
            // "R14  1:37|b1t|YEKINDAR|M4A4 . HS": " . " stands for the separator dot, which a console's code page
            // can't always pass.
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
            isMouseUsable = true;
            isMenuOpen = true;
        } else if (arg == "--bad-shots") {
            std::string value = next();
            if (value == "waiting") {
                badShotState = HudBadShotState::NotReady;
            } else if (sscanf_s(value.c_str(), "%d/%d", &badShotPosition, &badShotCount) == 2) {
                badShotState = HudBadShotState::Ready;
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
            // A menu toggle's flag (kHudToggles).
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
    auto renderFrame = [&](float dt) {
        io.DeltaTime = dt > 0.f ? dt : 1.f / 60.f;
        ImGui_ImplDX11_NewFrame();
        ImGui::NewFrame();
        if (renderer.backdrop != nullptr) {
            ImGui::GetBackgroundDrawList()->AddImage((ImTextureID)(intptr_t)renderer.backdrop, ImVec2(0, 0),
                                                     io.DisplaySize);
        }
        HudPanelStyle style = {fractionX, fractionY, isHovered, 0.63f, scale};
        style.isMouseUsable = isMouseUsable;
        style.isMenuOpen = isMenuOpen;
        style.hasCursor = cursorX >= 0.f;
        style.cursorX = cursorX;
        style.cursorY = cursorY;
        style.activeControl = activeControl;
        style.graphZoom = graphZoom;
        layout = DrawHudPanel(style, io.DisplaySize);
        HudButtonsPanelStyle buttonsStyle = {
            buttonsFractionX, buttonsFractionY, !isButtonsPlaced, isButtonsHovered, 0.63f, scale};
        buttonsStyle.isMouseUsable = isMouseUsable;
        buttonsStyle.hasCursor = cursorX >= 0.f;
        buttonsStyle.cursorX = cursorX;
        buttonsStyle.cursorY = cursorY;
        buttonsStyle.activeControl = activeControl;
        buttonsLayout = DrawHudButtonsPanel(buttonsStyle, layout, io.DisplaySize);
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
        // Every panel shown.
        float x0 = layout.position.x, y0 = layout.position.y;
        float x1 = layout.position.x + layout.size.x, y1 = layout.position.y + layout.size.y;
        ImVec2 others[2][2] = {{keysLayout.position, keysLayout.size}, {buttonsLayout.position, buttonsLayout.size}};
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

    // The font atlas is built on the first frames.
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
    publisher.badShotState = badShotState;
    publisher.badShotPosition = badShotPosition;
    publisher.badShotCount = badShotCount;
    publisher.hasPunch = hasPunchGame;
    publisher.punch = punchGame;
    publisher.connected = connectedTicks;
    publisher.hitPunchMs = hitPunchMs;
    publisher.isKillSteps = isKillSteps;
    publisher.hasKillLine = hasKillLine;
    publisher.isVictimView = isVictimView;
    publisher.killSheet = killSheet;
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
    // Rendering starts 256 ticks (two default graph widths) before the first tick asked for, so the slow-motion glide
    // has settled; the rows before that only fill the history, which keeps up to 640 ticks either way. Fixed rather
    // than tied to the history length, so a render lands on the same frame as before the history grew (tester
    // changelog v1).
    int warmFrom = firstWanted - 256;

    // Fast-forward: no rendering until then.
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
                // Like a paused demo: the same frame for a moment, so the animations settle.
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
        // The panel's CPU cost alone, on the last frame (what the plugin's "HUD panel: N us" log line measures).
        // With the same cursor and controls as the render (--controls, --cursor, --active), so their cost counts too.
        HudPanelStyle style = {fractionX, fractionY, isHovered, 0.63f, scale};
        style.isMouseUsable = isMouseUsable;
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
