#include "kill_sheet.h"

#include <cmath>
#include <iterator>

#include "hud_contract.h"
#include "hud_shot_index.h"
#include "win_files.h"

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
            row[kKillSheetKillerShot] = XlsxText(HudVerdictName(review.killerFirst.verdict));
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
            row[kKillSheetVictimFirstShot] = XlsxText(HudVerdictName(review.victimFirst.verdict));
        }
        row[kKillSheetTick] = XlsxNumber(kill.tick);
        sheet.rows.push_back(row);
    }
    return sheet;
}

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

std::wstring KillSheetPathFor(const std::wstring& demo) {
    std::wstring base = demo;
    size_t slash = base.find_last_of(L"\\/");
    size_t dot = base.find_last_of(L'.');
    if (dot != std::wstring::npos && (slash == std::wstring::npos || dot > slash)) {
        base.erase(dot);
    }
    return base + L".kills.xlsx";
}

std::wstring KillSheetFallbackFolder(const std::wstring& localAppData) {
    return localAppData + L"\\" + Widen(kHudDataFolder) + L"\\sheets";
}

KillSheetWrite WriteKillSheetFile(const std::wstring& path, const std::wstring& fallbackFolder,
                                  const std::string& bytes) {
    KillSheetWrite write;
    size_t slash = path.find_last_of(L"\\/");
    // No fallback folder (LOCALAPPDATA unset): only path.
    std::wstring fallback =
        fallbackFolder.empty() ? std::wstring()
                               : fallbackFolder + L"\\" + (slash == std::wstring::npos ? path : path.substr(slash + 1));
    for (const std::wstring& existing : {path, fallback}) {
        if (!existing.empty() && FileExists(existing)) {
            write.result = KillSheetResult::AlreadyThere;
            write.path = existing;
            return write;
        }
    }
    bool alreadyThere = false;
    std::string error;
    if (WriteNewFileAtomic(path, path + L".partial", bytes, &alreadyThere, &error)) {
        write.result = KillSheetResult::Written;
        write.path = path;
        return write;
    }
    if (alreadyThere) {
        write.result = KillSheetResult::AlreadyThere;
        write.path = path;
        return write;
    }
    if (fallback.empty()) {
        write.error = error;
        return write;
    }
    // The demo's folder can't be written (a read-only share, say): the fallback folder, made with its parents.
    std::string fallbackError;
    if (CreateFolderTree(fallbackFolder, &fallbackError) &&
        WriteNewFileAtomic(fallback, fallback + L".partial", bytes, &alreadyThere, &fallbackError)) {
        write.result = KillSheetResult::WrittenToFallback;
        write.path = fallback;
        return write;
    }
    if (alreadyThere) {
        write.result = KillSheetResult::AlreadyThere;
        write.path = fallback;
        return write;
    }
    write.error = error + "; " + fallbackError;
    return write;
}
