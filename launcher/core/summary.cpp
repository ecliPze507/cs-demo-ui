#include "summary.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace {

int Median(std::vector<int> values) {
    if (values.empty()) {
        return -1;
    }
    std::sort(values.begin(), values.end());
    return values[values.size() / 2];
}

int Percent(int part, int whole) { return whole > 0 ? (int)std::lround(100.0 * part / whole) : 0; }

std::vector<std::string> SplitCsvLine(const std::string& line) {
    std::vector<std::string> fields;
    std::stringstream stream(line);
    std::string field;
    while (std::getline(stream, field, ',')) {
        fields.push_back(field);
    }
    return fields;
}

}  // namespace

DemoSummary SummarizeBursts(const std::vector<HudIndexedBurst>& bursts, float tickInterval) {
    DemoSummary s;
    float interval = tickInterval > 0.f ? tickInterval : 1.f / 64.f;
    auto milliseconds = [&](int ticks) { return (int)std::lround(ticks * interval * 1000.f); };
    std::vector<int> tooEarly;
    std::vector<int> counterTooEarly;
    for (const HudIndexedBurst& burst : bursts) {
        if (!burst.isInMatch) {
            continue;
        }
        s.firstShots++;
        switch (burst.verdict) {
            case HudShotVerdict::Accurate:
                s.accurate++;
                s.tagged += burst.isStopFromHit ? 1 : 0;
                break;
            case HudShotVerdict::Moving:
                if (burst.ticksUntilAccurate > 0) {
                    s.tooEarly++;
                    tooEarly.push_back(milliseconds(burst.ticksUntilAccurate));
                } else if (burst.ticksUntilAccurate == kHudKeptMoving) {
                    s.keptMoving++;
                } else {
                    s.movingOther++;
                }
                switch (burst.keys) {
                    case HudMoveKeys::Holding:
                        s.holding++;
                        break;
                    case HudMoveKeys::Gliding:
                        s.gliding++;
                        break;
                    case HudMoveKeys::CounterStrafing:
                        s.counterStrafing++;
                        if (burst.ticksUntilAccurate > 0) {
                            counterTooEarly.push_back(milliseconds(burst.ticksUntilAccurate));
                        }
                        break;
                    case HudMoveKeys::Other:
                        s.otherKeys++;
                        break;
                    default:
                        s.unknownKeys++;
                        break;
                }
                break;
            case HudShotVerdict::InAir:
                s.inAir++;
                break;
            case HudShotVerdict::Recovering:
                s.recovering++;
                break;
            case HudShotVerdict::Borderline:
                s.atLimit++;
                break;
            default:
                s.unknown++;
                break;
        }
    }
    s.medianTooEarlyMs = Median(tooEarly);
    s.medianCounterStrafingMs = Median(counterTooEarly);
    return s;
}

std::string SummaryOwner(const std::string& name) {
    if (name.empty()) {
        return "your";
    }
    std::string clean = name;
    for (char& c : clean) {
        if ((unsigned char)c < 0x20 || c == 0x7f) {
            c = ' ';
        }
    }
    return clean + "'s";
}

std::string PractiseLine(const DemoSummary& s, const std::string& name) {
    int moving = s.tooEarly + s.keptMoving + s.movingOther;
    // The kind with the most shots; a tie goes to the one listed first, the simplest to fix.
    int best = std::max({s.holding, s.gliding, s.counterStrafing});
    if (best < kPractiseMinShots) {
        return "";
    }
    // Said to the player: "you" for the account signed in, else the same advice in general terms.
    bool isYou = name.empty();
    std::string owner = SummaryOwner(name);
    char line[480];
    if (s.holding == best) {
        snprintf(line, sizeof(line),
                 "One thing to practise: %d of %s %d moving first shots went with a movement key still held. Let "
                 "go and counter-strafe before %s.",
                 s.holding, owner.c_str(), moving, isYou ? "you shoot" : "shooting");
    } else if (s.gliding == best) {
        snprintf(line, sizeof(line),
                 "One thing to practise: %d of %s %d moving first shots went while %s to a stop after "
                 "letting go of the key. Tap the opposite key to stop sooner.",
                 s.gliding, owner.c_str(), moving, isYou ? "you glided" : "gliding");
    } else {
        std::string howEarly = s.medianCounterStrafingMs > 0
                                   ? ", a median " + std::to_string(s.medianCounterStrafingMs) + " ms too early"
                                   : "";
        snprintf(line, sizeof(line),
                 "One thing to practise: %d of %s %d moving first shots went mid counter-strafe%s. Wait a moment "
                 "longer before %s.",
                 s.counterStrafing, owner.c_str(), moving, howEarly.c_str(), isYou ? "you fire" : "firing");
    }
    return line;
}

std::vector<std::string> FormatSummary(const DemoSummary& s, const std::string& name) {
    std::vector<std::string> lines;
    if (s.firstShots == 0) {
        return lines;
    }
    // A name keeps its own case ("w0nderful's").
    std::string owner = name.empty() ? "Your" : SummaryOwner(name);
    lines.push_back(owner + " first shots in this demo (each burst's first, warmup left out):");
    std::string counts = "  " + std::to_string(s.firstShots) + " first shots: " + std::to_string(s.accurate) +
                         " accurate (" + std::to_string(Percent(s.accurate, s.firstShots)) + "%)";
    if (s.tagged > 0) {
        counts += ", " + std::to_string(s.tagged) + " of them tagged";
    }
    counts += ", " + std::to_string(s.tooEarly) + " too early";
    if (s.medianTooEarlyMs > 0) {
        counts += " (median " + std::to_string(s.medianTooEarlyMs) + " ms)";
    }
    counts += ", " + std::to_string(s.keptMoving) + " kept moving, " + std::to_string(s.inAir) + " in the air";
    if (s.recovering > 0) {
        counts += ", " + std::to_string(s.recovering) + " still recovering from a landing, draw or scope";
    }
    if (s.atLimit > 0) {
        counts += ", " + std::to_string(s.atLimit) + " at the limit";
    }
    if (s.movingOther > 0) {
        counts += ", " + std::to_string(s.movingOther) + " moving with no stop seen";
    }
    if (s.unknown > 0) {
        counts += ", " + std::to_string(s.unknown) + " unknown";
    }
    lines.push_back(counts);
    std::string practise = PractiseLine(s, name);
    if (!practise.empty()) {
        lines.push_back("  " + practise);
    }
    return lines;
}

std::string ProgressCsvHeader() {
    return "date,demo,map,steamid,first_shots,accurate,tagged,too_early,median_too_early_ms,kept_moving,"
           "moving_other,in_air,at_limit,unknown,holding,gliding,counter_strafing\n";
}

// A field as progress.csv stores it: no commas or line breaks.
static std::string CsvField(std::string text) {
    std::replace(text.begin(), text.end(), ',', ' ');
    std::replace(text.begin(), text.end(), '\n', ' ');
    std::replace(text.begin(), text.end(), '\r', ' ');
    return text;
}

std::string ProgressCsvRow(const std::string& date, const std::string& demo, const std::string& map, uint64_t steamId,
                           const DemoSummary& s) {
    std::ostringstream row;
    row << CsvField(date) << ',' << CsvField(demo) << ',' << CsvField(map) << ',' << steamId << ',' << s.firstShots
        << ',' << s.accurate << ',' << s.tagged << ',' << s.tooEarly << ',' << s.medianTooEarlyMs << ',' << s.keptMoving
        << ',' << s.movingOther << ',' << s.inAir << ',' << s.atLimit << ',' << s.unknown << ',' << s.holding << ','
        << s.gliding << ',' << s.counterStrafing << '\n';
    return row.str();
}

std::string ProgressCsvWith(const std::string& csvText, const std::string& row, uint64_t steamId,
                            const std::string& demo) {
    std::string id = std::to_string(steamId);
    std::string stored = CsvField(demo);
    std::string out;
    std::stringstream stream(csvText);
    std::string line;
    while (std::getline(stream, line)) {
        std::string bare = !line.empty() && line.back() == '\r' ? line.substr(0, line.size() - 1) : line;
        std::vector<std::string> fields = SplitCsvLine(bare);
        if (fields.size() >= 4 && fields[0] != "date" && fields[1] == stored && fields[3] == id) {
            continue;  // this demo's earlier row: the new one replaces it
        }
        if (!bare.empty()) {
            out += line + "\n";
        }
    }
    if (out.empty()) {
        out = ProgressCsvHeader();
    }
    return out + row;
}

PooledProgress PoolProgress(const std::string& csvText, uint64_t steamId, const std::string& demo, int last) {
    std::vector<std::vector<std::string>> rows;
    std::stringstream stream(csvText);
    std::string line;
    std::string id = std::to_string(steamId);
    std::string stored = CsvField(demo);
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        std::vector<std::string> fields = SplitCsvLine(line);
        if (fields.size() >= 6 && fields[3] == id && fields[1] != stored && fields[0] != "date") {
            rows.push_back(fields);
        }
    }
    // Newest first, each demo once: a file from before reruns replaced their row can hold one several times.
    PooledProgress pooled;
    std::vector<std::string> seen;
    for (size_t i = rows.size(); i-- > 0 && pooled.demos < last;) {
        if (std::find(seen.begin(), seen.end(), rows[i][1]) != seen.end()) {
            continue;
        }
        seen.push_back(rows[i][1]);
        pooled.demos++;
        pooled.firstShots += atoi(rows[i][4].c_str());
        pooled.accurate += atoi(rows[i][5].c_str());
    }
    return pooled;
}

std::string PooledLine(const PooledProgress& pooled, const std::string& name) {
    if (pooled.demos <= 0 || pooled.firstShots <= 0) {
        return "";
    }
    std::string owner = name.empty() ? "Your" : SummaryOwner(name);
    std::string which =
        pooled.demos == 1 ? " other demo: " : " last " + std::to_string(pooled.demos) + " other demos together: ";
    return owner + which + std::to_string((int)std::lround(100.0 * pooled.accurate / pooled.firstShots)) +
           "% accurate of " + std::to_string(pooled.firstShots) + " first shots.";
}
