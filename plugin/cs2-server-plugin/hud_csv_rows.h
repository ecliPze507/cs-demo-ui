#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct HudHistorySample;
struct HudShotMarker;
struct HudShotSummary;
struct HudSnapshot;

// The rows of the CSV logs (hud_csv.h), built column by column, each with its name: a log's header is its first row's
// names, so the two can't drift apart. Pure, for the unit tests.
class HudCsvLine {
   public:
    void Int(const char* name, long long value);
    // Empty when not has: a value the HUD doesn't know.
    void IntIf(const char* name, bool has, long long value);
    void Unsigned(const char* name, unsigned long long value);
    void Text(const char* name, const char* value);  // nullptr: empty
    void Number(const char* name, const char* format, double value);
    void NumberIf(const char* name, bool has, const char* format, double value);

    const std::vector<const char*>& Names() const { return names_; }
    std::string Header() const;
    const std::string& Values() const { return values_; }

   private:
    void Add(const char* name, const char* value);

    std::vector<const char*> names_;
    std::string values_;
};

// hud-ticks.csv: the spectated player on one tick, with the shots the panel took on it (HudSnapshot::shotsTaken,
// shotList). demoPredict: cl_demo_predict, nullptr when it can't be read.
HudCsvLine HudCsvTickLine(const HudSnapshot& s, const int64_t* demoPredict);
// hud-frames.csv: one frame in slow motion.
HudCsvLine HudCsvFrameLine(const HudSnapshot& s);
// hud-undrawn.csv: a tick the game drew no frame on, filled in the key lanes.
HudCsvLine HudCsvUndrawnLine(int tick, uint64_t steamId, int keysTick, bool hasButtons, uint64_t buttons);

// hud-shots.csv: one player's shots at one update, as the first-shot tally took them (measurement spec G12).
// source: "watched" (the spectated player, from the shot row) or "background" (everyone else). speed -1: unknown.
struct HudShotRow {
    int tick = 0;
    uint64_t steamId = 0;
    int round = -1;
    int shots = 0;
    float speed = -1.f;
    float threshold = 0.f;
    int isOnGround = -1;
    const char* verdict = "";
    const char* source = "";
    const char* record = "";  // added, replaced, duplicate
    // G15: the weapon's m_fLastShotTime and the shooter's m_flSimulationTime at the network update, -1 unknown.
    float lastShotTime = -1.f;
    float simulationTime = -1.f;
    bool isTickRead = true;  // false: the game never read the shot's tick, the verdict is from the readings around it
    // HudVerdictSourceName; a recovering shot's cause ("landing", "drew", "scoped"), else empty.
    const char* verdictSource = "";
    const char* cause = "";
    // HudJudgeLiveShot's facts: "file" (the history file's shot table), "extra" (the ticks read, with Extra's attack
    // time for the punch), "live" (the ticks read).
    const char* facts = "";
};
HudCsvLine HudCsvShotLine(const HudShotRow& row);

// hud-players.csv: every alive player on each new tick (tests T1, T4).
struct HudProbeRow {
    int tick = 0;
    uint64_t steamId = 0;
    int pawnIndex = 0;
    float position[3] = {};
    bool hasServerVelocity = false;
    float serverVelocity[3] = {};
    int interpolationFrame = -1;
    const char* weaponClassName = nullptr;
    int weaponMode = -1;
    int isScoped = -1;
    // Key timing (M4): when this tick's snapshot was simulated, and the keys the HUD would show for this player.
    bool hasSimulationTime = false;
    float simulationTime = 0.f;
    uint64_t buttons = 0;
    bool hasButtons = false;
};
HudCsvLine HudCsvProbeLine(const HudProbeRow& row);

// hud-drawn.csv: the spectated player on one frame, read as it's about to be drawn (after the frame's network update
// and TrueView's run of the player) and at the frame's start (what the panel took), to find the tick TrueView draws
// them at. Ticks -1: unknown.
struct HudDrawnRow {
    int frame = 0;
    int tick = 0;  // the demo's tick counter at the frame's start
    bool isPaused = false;
    float timeScale = 1.f;
    bool isSkipping = false;
    uint64_t steamId = 0;
    int pawnIndex = 0;
    bool isAlive = false;
    // At the frame's start: the tick on screen, the position, the simulation time, the latest decoded command's tick.
    int startShownTick = -1;
    float startPosition[3] = {};
    bool hasStartSimulationTime = false;
    float startSimulationTime = 0.f;
    int startCommandTick = -1;
    int networkUpdates = 0;  // between the frame's start and the draw
    // About to be drawn: the same, the rendered origin beside the network one, the controller's tick base, velocities.
    int shownTick = -1;
    bool hasNetworkOrigin = false;
    float networkOrigin[3] = {};
    bool hasAbsOrigin = false;
    float absOrigin[3] = {};
    bool hasSimulationTime = false;
    float simulationTime = 0.f;
    int commandTick = -1;
    bool hasTickBase = false;
    uint32_t tickBase = 0;
    bool hasClientVelocity = false;
    float clientVelocity[3] = {};
    bool hasServerVelocity = false;
    float serverVelocity[3] = {};
};
HudCsvLine HudCsvDrawnLine(const HudDrawnRow& row);

// hud-graph.csv: one row per sample of the graph, per shot marker, and the last burst, of one dump.
struct HudCsvGraphDump {
    int dump = 0;
    const char* reason = "";
    int frameTick = 0;
    uint64_t steamId = 0;
};
HudCsvLine HudCsvGraphSampleLine(const HudCsvGraphDump& dump, const HudHistorySample& sample);
HudCsvLine HudCsvGraphMarkerLine(const HudCsvGraphDump& dump, const HudShotMarker& marker);
HudCsvLine HudCsvGraphSummaryLine(const HudCsvGraphDump& dump, const HudShotSummary& summary);
