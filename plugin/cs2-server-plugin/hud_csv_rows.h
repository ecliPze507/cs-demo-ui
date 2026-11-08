#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct HudHistorySample;
struct HudShotMarker;
struct HudShotSummary;
struct HudSnapshot;

class HudCsvLine {
   public:
    void Int(const char* name, long long value);
    // Empty: unknown.
    void IntIf(const char* name, bool has, long long value);
    void Unsigned(const char* name, unsigned long long value);
    void Text(const char* name, const char* value);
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

HudCsvLine HudCsvTickLine(const HudSnapshot& s, const int64_t* demoPredict);
HudCsvLine HudCsvFrameLine(const HudSnapshot& s);
HudCsvLine HudCsvUndrawnLine(int tick, uint64_t steamId, int keysTick, bool hasButtons, uint64_t buttons);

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
    // The weapon's m_fLastShotTime and the shooter's m_flSimulationTime at the network update.
    float lastShotTime = -1.f;
    float simulationTime = -1.f;
    bool isTickRead = true;
    const char* verdictSource = "";
    const char* cause = "";
    const char* facts = "";
};
HudCsvLine HudCsvShotLine(const HudShotRow& row);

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
    bool hasSimulationTime = false;
    float simulationTime = 0.f;
    uint64_t buttons = 0;
    bool hasButtons = false;
};
HudCsvLine HudCsvProbeLine(const HudProbeRow& row);

// Ticks -1: unknown.
struct HudDrawnRow {
    int frame = 0;
    int tick = 0;
    bool isPaused = false;
    float timeScale = 1.f;
    bool isSkipping = false;
    uint64_t steamId = 0;
    int pawnIndex = 0;
    bool isAlive = false;
    int startShownTick = -1;
    float startPosition[3] = {};
    bool hasStartSimulationTime = false;
    float startSimulationTime = 0.f;
    int startCommandTick = -1;
    int networkUpdates = 0;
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

struct HudCsvGraphDump {
    int dump = 0;
    const char* reason = "";
    int frameTick = 0;
    uint64_t steamId = 0;
};
HudCsvLine HudCsvGraphSampleLine(const HudCsvGraphDump& dump, const HudHistorySample& sample);
HudCsvLine HudCsvGraphMarkerLine(const HudCsvGraphDump& dump, const HudShotMarker& marker);
HudCsvLine HudCsvGraphSummaryLine(const HudCsvGraphDump& dump, const HudShotSummary& summary);
