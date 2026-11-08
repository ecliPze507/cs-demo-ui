#include "hud_csv.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "convars.h"
#include "hud_dev.h"
#include "hud_playback.h"
#include "hud_shots.h"
#include "hud_speed_history.h"
#include "hud_state.h"
#include "icvar.h"
#include "log.h"

// Each file opens on its first row, with that row's names as the header.
struct CsvFile {
    const char* name;
    int flushEvery;  // rows; 0: the writer flushes
    FILE* file = nullptr;
    bool hasFailed = false;
    int rowsSinceFlush = 0;
};

static CsvFile ticksFile = {"hud-ticks.csv", 32};
static CsvFile probeFile = {"hud-players.csv", 320};
static CsvFile framesFile = {"hud-frames.csv", 32};
static CsvFile undrawnFile = {"hud-undrawn.csv", 1};
static CsvFile shotsFile = {"hud-shots.csv", 1};
static CsvFile graphFile = {"hud-graph.csv", 0};
static CsvFile drawnFile = {"hud-drawn.csv", 64};
static CsvFile* const kFiles[] = {&ticksFile, &probeFile, &framesFile, &undrawnFile,
                                  &shotsFile, &graphFile, &drawnFile};

static bool isEnabled = false;
static bool hasCheckedEnvironment = false;
static int graphDumps = 0;
static int lastProbedTick = -1;
static CachedConVar demoPredictConVar = {"cl_demo_predict"};

static void WriteLine(CsvFile& to, const HudCsvLine& line) {
    if (to.file == nullptr) {
        if (to.hasFailed) {
            return;
        }
        to.file = fopen(to.name, "w");
        if (to.file == nullptr) {
            to.hasFailed = true;
            Log("HUD CSV: %s can't be opened", to.name);
            return;
        }
        fprintf(to.file, "%s\n", line.Header().c_str());
        Log("HUD CSV: writing %s", to.name);
    }
    fprintf(to.file, "%s\n", line.Values().c_str());
    if (to.flushEvery > 0 && ++to.rowsSinceFlush >= to.flushEvery) {
        to.rowsSinceFlush = 0;
        fflush(to.file);
    }
}

static void SetHudCsvEnabled(bool enabled) {
    isEnabled = enabled;
    if (!enabled) {
        for (CsvFile* csv : kFiles) {
            if (csv->file != nullptr) {
                fclose(csv->file);
                csv->file = nullptr;
            }
            csv->hasFailed = false;
            csv->rowsSinceFlush = 0;
        }
        Log("HUD CSV: closed");
    }
}

static void OnHudCsvChanged(CConVar<bool>* convar, CSplitScreenSlot slot, const bool* newValue, const bool* oldValue) {
    SetHudCsvEnabled(*newValue);
    Log("HUD CSV %s", *newValue ? "enabled" : "disabled");
}

static CConVar<bool> hud_csv("hud_csv", FCVAR_RELEASE,
                             "Writes what the HUD reads to hud-*.csv next to cs2.exe (hud-ticks.csv: one row per "
                             "demo tick). 1 to enable.",
                             false, OnHudCsvChanged);

bool HudCsvIsEnabled() { return isEnabled; }

void HudCsvOnFrameStart() {
    if (!hasCheckedEnvironment) {
        hasCheckedEnvironment = true;
        const char* value = getenv("HUD_CSV");
        if (value != NULL && strcmp(value, "1") == 0) {
            SetHudCsvEnabled(true);
            Log("HUD CSV enabled by HUD_CSV=1");
        }
    }
}

void HudCsvWriteRow(const HudSnapshot& s) {
    // A row for each frame that shows a new tick, with the shots the panel took: a frame that repeats the tick takes
    // none (the panel holds them for the next tick), so the log has every shot where the panel has it. A tick can get
    // a second row after a frame without a player; its shots aren't written twice.
    if (!isEnabled || !s.isValid || s.isRepeatFrame) {
        return;
    }
    int64_t demoPredict = 0;
    bool hasDemoPredict = ReadConVarInt64(demoPredictConVar, &demoPredict);
    WriteLine(ticksFile, HudCsvTickLine(s, hasDemoPredict ? &demoPredict : nullptr));
}

void HudCsvWriteFrameRow(const HudSnapshot& s) {
    // Slow motion only, where the panel glides between ticks (measurement spec G4): elsewhere a frame shows its tick.
    if (!isEnabled || !s.isValid || s.isSkipping || !(s.timeScale > 0.f) || s.timeScale > kHudSmoothMaxTimeScale) {
        return;
    }
    WriteLine(framesFile, HudCsvFrameLine(s));
}

void HudCsvWriteShotRow(const HudShotRow& row) {
    if (isEnabled) {
        WriteLine(shotsFile, HudCsvShotLine(row));
    }
}

bool HudCsvIsDrawnLogOn() { return isEnabled && HudIsDrawnLogOn(); }

void HudCsvWriteDrawnRow(const HudDrawnRow& row) {
    if (HudCsvIsDrawnLogOn()) {
        WriteLine(drawnFile, HudCsvDrawnLine(row));
    }
}

void HudCsvWriteUndrawnRow(int tick, uint64_t steamId, int keysTick, bool hasButtons, uint64_t buttons) {
    if (isEnabled) {
        WriteLine(undrawnFile, HudCsvUndrawnLine(tick, steamId, keysTick, hasButtons, buttons));
    }
}

bool HudCsvIsProbing(int tick) {
    if (!isEnabled || probeFile.hasFailed || tick == lastProbedTick) {
        return false;
    }
    lastProbedTick = tick;
    return true;
}

void HudCsvWriteProbeRow(const HudProbeRow& row) {
    if (isEnabled) {
        WriteLine(probeFile, HudCsvProbeLine(row));
    }
}

void HudCsvOnDemoStopped() {
    lastProbedTick = -1;
    for (CsvFile* csv : kFiles) {
        if (csv->file != nullptr) {
            fflush(csv->file);
        }
    }
}

void HudCsvWriteGraphDump(const char* reason, int frameTick, uint64_t steamId, const HudSpeedHistory& history,
                          const HudShotTracker& tracker) {
    if (!isEnabled) {
        return;
    }
    HudCsvGraphDump dump;
    dump.dump = ++graphDumps;
    dump.reason = reason;
    dump.frameTick = frameTick;
    dump.steamId = steamId;
    if (!history.IsEmpty()) {
        int newest = history.NewestTick();
        for (int tick = newest - kHudHistoryTicks + 1; tick <= newest; tick++) {
            const HudHistorySample* sample = history.At(tick);
            if (sample != NULL) {
                WriteLine(graphFile, HudCsvGraphSampleLine(dump, *sample));
            }
        }
    }
    for (int i = 0; i < tracker.MarkerCount(); i++) {
        WriteLine(graphFile, HudCsvGraphMarkerLine(dump, tracker.Marker(i)));
    }
    if (tracker.Summary().hasShot) {
        WriteLine(graphFile, HudCsvGraphSummaryLine(dump, tracker.Summary()));
    }
    if (graphFile.file != nullptr) {
        fflush(graphFile.file);
    }
}
