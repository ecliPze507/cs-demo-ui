// hud_tests.exe --replay [--spikes] file.csv [more.csv ...]
//
// Feeds the per-tick inputs a run logged in hud-ticks.csv (HUD_CSV=1) through HudVelocityTracker with the networked
// velocity hidden, and scores the result against that networked velocity, like test T2. Lets the position fallback be
// tuned against real in-game data without starting CS2.
#include "replay.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "hud_velocity.h"

namespace {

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

struct Row {
    int tick;
    std::string steamId;
    HudVelocityInput input;
    bool hasTruth;
    float truth;
    bool showsThreshold;
    float threshold;
    float shown;  // filled by the replay
};

bool ReplayFile(const char* path, bool showSpikes) {
    std::ifstream file(path);
    std::string line;
    if (!std::getline(file, line)) {
        fprintf(stderr, "%s: empty\n", path);
        return false;
    }
    std::vector<std::string> header = Split(line);
    std::map<std::string, size_t> column;
    for (size_t i = 0; i < header.size(); i++) {
        column[header[i]] = i;
    }
    const char* needed[] = {"demo_tick", "steamid", "pawn",     "alive",           "x",        "y",        "z",
                            "interp_frame", "server_vx", "server_vy", "shows_threshold", "threshold"};
    for (const char* name : needed) {
        if (column.find(name) == column.end()) {
            fprintf(stderr, "%s: no column %s\n", path, name);
            return false;
        }
    }

    std::vector<Row> rows;
    while (std::getline(file, line)) {
        std::vector<std::string> f = Split(line);
        if (f.size() < header.size()) {
            continue;  // the last row, cut when the game closed
        }
        Row row = {};
        row.tick = std::stoi(f[column["demo_tick"]]);
        row.steamId = f[column["steamid"]];
        row.input.tick = row.tick;
        row.input.pawnIndex = std::stoi(f[column["pawn"]]);
        row.input.isAlive = f[column["alive"]] == "1";
        row.input.x = std::stof(f[column["x"]]);
        row.input.y = std::stof(f[column["y"]]);
        row.input.z = std::stof(f[column["z"]]);
        int interpolationFrame = std::stoi(f[column["interp_frame"]]);
        row.input.hasInterpolationFrame = interpolationFrame >= 0;
        row.input.interpolationFrame = (uint8_t)(interpolationFrame & 0xff);
        const std::string& vx = f[column["server_vx"]];
        const std::string& vy = f[column["server_vy"]];
        row.hasTruth = !vx.empty() && !vy.empty();
        row.truth = row.hasTruth ? std::hypot(std::stof(vx), std::stof(vy)) : 0.f;
        row.showsThreshold = f[column["shows_threshold"]] == "1";
        const std::string& threshold = f[column["threshold"]];
        row.threshold = threshold.empty() ? 0.f : std::stof(threshold);
        rows.push_back(row);
    }

    HudVelocityTracker tracker;
    for (Row& row : rows) {
        row.shown = tracker.Update(row.input).speed;
    }

    // --spikes prints the inputs before every reading above 350 u/s.
    if (showSpikes) {
        for (size_t i = 0; i < rows.size(); i++) {
            if (rows[i].input.isAlive && rows[i].shown > 350.f) {
                printf("  spike at tick %d:\n", rows[i].tick);
                for (size_t j = i >= 8 ? i - 8 : 0; j <= i + 2 && j < rows.size(); j++) {
                    printf("    %d pawn %d x %.3f y %.3f z %.3f interp %d truth %.1f shown %.1f\n", rows[j].tick,
                           rows[j].input.pawnIndex, rows[j].input.x, rows[j].input.y, rows[j].input.z,
                           rows[j].input.interpolationFrame, rows[j].truth, rows[j].shown);
                }
            }
        }
    }

    int above350 = 0, moving = 0, falseZeros = 0;
    float maximum = 0.f;
    std::vector<float> errors;
    for (const Row& row : rows) {
        if (!row.input.isAlive) {
            continue;
        }
        maximum = std::max(maximum, row.shown);
        above350 += row.shown > 350.f;
        if (row.hasTruth) {
            errors.push_back(std::fabs(row.shown - row.truth));
            if (row.truth > 50.f) {
                moving++;
                falseZeros += row.shown < 1.f;
            }
        }
    }
    std::sort(errors.begin(), errors.end());
    auto percentile = [&](double p) { return errors.empty() ? 0.f : errors[(size_t)(p * (errors.size() - 1))]; };

    // Above/below threshold agreement, away from (more than 7 ticks from) a crossing of the networked value.
    std::set<std::pair<std::string, int>> crossings;
    const Row* previous = nullptr;
    for (const Row& row : rows) {
        if (!row.input.isAlive || !row.showsThreshold || !row.hasTruth) {
            continue;
        }
        if (previous != nullptr && previous->steamId == row.steamId &&
            (previous->truth > row.threshold) != (row.truth > row.threshold)) {
            crossings.insert({row.steamId, row.tick});
        }
        previous = &row;
    }
    int agreeAway = 0, totalAway = 0;
    for (const Row& row : rows) {
        if (!row.input.isAlive || !row.showsThreshold || !row.hasTruth) {
            continue;
        }
        bool isNear = false;
        for (int offset = -7; offset <= 7 && !isNear; offset++) {
            isNear = crossings.count({row.steamId, row.tick + offset}) > 0;
        }
        if (!isNear) {
            totalAway++;
            agreeAway += (row.shown > row.threshold) == (row.truth > row.threshold);
        }
    }

    printf("%s\n  rows %zu, max %.1f u/s, above 350: %d, false zeros %d/%d (%.1f%%), error median %.1f p90 %.1f u/s, "
           "threshold agreement away from crossings %.1f%%\n",
           path, rows.size(), maximum, above350, falseZeros, moving, moving ? 100.0 * falseZeros / moving : 0.0,
           percentile(0.5), percentile(0.9), totalAway ? 100.0 * agreeAway / totalAway : 0.0);
    return true;
}

}  // namespace

int RunReplay(int argc, char** argv) {
    bool ok = true;
    bool showSpikes = false;
    for (int i = 2; i < argc; i++) {
        if (std::string(argv[i]) == "--spikes") {
            showSpikes = true;
            continue;
        }
        ok = ReplayFile(argv[i], showSpikes) && ok;
    }
    return ok ? 0 : 1;
}
