#include "hud_kill_sheet.h"

#include <cmath>
#include <iterator>

#include "hud_panel_model.h"
#include "hud_shots.h"
#include "text.h"

enum KillSheetColumn : int {
    kKillSheetNumber,
    kKillSheetRound,
    kKillSheetClock,
    kKillSheetKiller,
    kKillSheetVictim,
    kKillSheetWeapon,
    kKillSheetHow,
    kKillSheetDistance,
    kKillSheetKillerShot,
    kKillSheetKillerTiming,
    kKillSheetKillerShots,
    kKillSheetVictimShot,
    kKillSheetVictimFirstShot,
    kKillSheetTick,
    kKillSheetCall,
    kKillSheetNotes,
    kKillSheetColumns,
};

// In KillSheetColumn's order: the header, and the width in characters.
static const struct {
    const char* header;
    double width;
} kKillSheetLayout[] = {
    {"#", 5},
    {"Round", 7},
    {"Clock", 7},
    {"Killer", 18},
    {"Victim", 18},
    {"Weapon", 13},
    {"How", 16},
    {"Distance (m)", 12},
    {"Killer's first shot", 18},
    {"Timing", 22},
    {"Killer's shots", 13},
    {"Victim shot", 11},
    {"Victim's first shot", 18},
    {"Tick", 9},
    {"Your call", 12},
    {"Notes", 48},
};
static_assert(std::size(kKillSheetLayout) == kKillSheetColumns);

// The answers the call column offers; anything else can still be typed.
static const char* const kKillSheetCalls[] = {"accurate", "inaccurate", "unsure"};

// A unit is an inch.
constexpr double kMetresPerUnit = 0.0254;

XlsxSheet KillSheetFor(const HudHistoryFile& file, const HudFileReview& fileReview) {
    XlsxSheet sheet;
    sheet.name = "Kills";
    for (const auto& column : kKillSheetLayout) {
        sheet.header.push_back(column.header);
        sheet.widths.push_back(column.width);
    }
    sheet.listColumn = kKillSheetCall;
    sheet.listValues.assign(std::begin(kKillSheetCalls), std::end(kKillSheetCalls));

    auto name = [&](int row) { return row >= 0 && row < file.PlayerCount() ? file.PlayerName(row) : std::string(); };
    float interval = file.TickInterval();
    for (const HudKillReview& review : HudReviewKills(file, fileReview.killStops, fileReview.bursts)) {
        const HudFileKill& kill = review.kill;
        std::vector<XlsxCell> row((size_t)kKillSheetColumns);
        row[kKillSheetNumber] = XlsxNumber(review.stop.number);
        if (kill.round > 0) {
            row[kKillSheetRound] = XlsxNumber(kill.round);
        }
        char clock[16];
        HudFormatRoundClock(kill, clock, sizeof(clock));
        row[kKillSheetClock] = XlsxText(clock);
        row[kKillSheetKiller] = XlsxText(name(review.stop.killer));
        row[kKillSheetVictim] = XlsxText(name(review.stop.victim));
        row[kKillSheetWeapon] = XlsxText(HudKillWeaponName(kill));
        row[kKillSheetHow] = XlsxText(HudKillNotes(kill));
        if (kill.distance >= 0.f) {
            row[kKillSheetDistance] = XlsxNumber(std::round(kill.distance * kMetresPerUnit * 10.0) / 10.0);
        }
        if (review.hasKillerShot) {
            row[kKillSheetKillerShot] = XlsxText(HudKillSheetWord(review.killerFirst.verdict));
            char timing[48];
            HudFormatShotTiming(review.killerFirst, interval, timing, sizeof(timing));
            row[kKillSheetKillerTiming] = XlsxText(timing);
            row[kKillSheetKillerShots] = XlsxNumber(review.killerShots);
        } else {
            row[kKillSheetKillerShot] = XlsxText("no shot");
        }
        row[kKillSheetVictimShot] = XlsxText(!review.hasVictimShot        ? "no"
                                             : review.didVictimShootFirst ? "first"
                                                                          : "back");
        if (review.hasVictimShot) {
            row[kKillSheetVictimFirstShot] = XlsxText(HudKillSheetWord(review.victimFirst.verdict));
        }
        row[kKillSheetTick] = XlsxNumber(kill.tick);
        sheet.rows.push_back(row);
    }
    return sheet;
}

std::string HudKillSheetWord(HudShotVerdict verdict) { return Lower(HudLookOf(verdict).word); }

bool BuildKillSheet(const HudHistoryFile& file, XlsxSheet* sheet, int* kills, std::string* error) {
    if (!file.HasKillTable()) {
        *error = "the history file has no kill table";
        return false;
    }
    HudFileReview review;
    if (!HudReviewFile(file, &review, error)) {
        return false;
    }
    *sheet = KillSheetFor(file, review);
    *kills = (int)review.killStops.size();
    return true;
}
