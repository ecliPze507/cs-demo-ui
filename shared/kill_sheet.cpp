#include "kill_sheet.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cmath>

#include "hud_shot_index.h"

const char* const kKillSheetCalls[3] = {"accurate", "inaccurate", "unsure"};

// A unit is an inch.
constexpr double kMetresPerUnit = 0.0254;

XlsxSheet KillSheetFor(const HudHistoryFile& file, const std::vector<HudKillReview>& reviews) {
    XlsxSheet sheet;
    sheet.name = "Kills";
    sheet.header = {"#",
                    "Round",
                    "Clock",
                    "Killer",
                    "Victim",
                    "Weapon",
                    "How",
                    "Distance (m)",
                    "Killer's first shot",
                    "Timing",
                    "Killer's shots",
                    "Victim shot",
                    "Victim's first shot",
                    "Tick",
                    "Your call",
                    "Notes"};
    sheet.widths = {5, 7, 7, 18, 18, 13, 16, 12, 18, 22, 13, 11, 18, 9, 12, 48};
    sheet.listColumn = kKillSheetCall;
    sheet.listValues.assign(kKillSheetCalls, kKillSheetCalls + 3);

    auto name = [&](int row) { return row >= 0 && row < file.PlayerCount() ? file.PlayerName(row) : std::string(); };
    float interval = file.TickInterval();
    for (const HudKillReview& review : reviews) {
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
            HudFormatBurstTiming(review.killerFirst, interval, timing, sizeof(timing));
            row[kKillSheetKillerTiming] = XlsxText(timing);
            row[kKillSheetKillerShots] = XlsxNumber(review.killerShots);
        } else {
            row[kKillSheetKillerShot] = XlsxText("no shot");
        }
        row[kKillSheetVictimShot] = XlsxText(!review.hasVictimShot         ? "no"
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
    std::vector<std::vector<int>> shotTicks;
    if (!HudPlayerShotTicks(file, &shotTicks)) {
        *error = "the history file can't be read";
        return false;
    }
    std::vector<HudKillStop> stops = HudKillStops(file, shotTicks);
    std::vector<std::vector<HudIndexedBurst>> bursts((size_t)file.PlayerCount());
    for (int player = 0; player < file.PlayerCount(); player++) {
        if (!HudIndexBursts(file, player, &bursts[(size_t)player])) {
            *error = "the history file can't be read";
            return false;
        }
    }
    *sheet = KillSheetFor(file, HudReviewKills(file, stops, bursts));
    *kills = (int)stops.size();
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

std::wstring KillSheetFallbackFolder(const std::wstring& localAppData) { return localAppData + L"\\cs-demo-ui\\sheets"; }

std::string KillSheetUtf8(const std::wstring& text) {
    if (text.empty()) {
        return "";
    }
    int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0, nullptr, nullptr);
    std::string utf8((size_t)(length > 0 ? length : 0), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), utf8.data(), length, nullptr, nullptr);
    return utf8;
}

static bool IsFile(const std::wstring& path) {
    DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

static std::string WhyNot(const char* what, const std::wstring& path, DWORD error) {
    return std::string(what) + " " + KillSheetUtf8(path) + " (error " + std::to_string(error) + ")";
}

// Writes bytes to path + ".partial", then renames it to path, which must not exist. alreadyThere: it did.
static bool WriteNew(const std::wstring& path, const std::string& bytes, bool* alreadyThere, std::string* error) {
    std::wstring partial = path + L".partial";
    HANDLE file =
        CreateFileW(partial.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        *error = WhyNot("can't create", partial, GetLastError());
        return false;
    }
    size_t done = 0;
    bool isOk = true;
    while (isOk && done < bytes.size()) {
        DWORD written = 0;
        DWORD chunk = (DWORD)(bytes.size() - done < (1u << 20) ? bytes.size() - done : (1u << 20));
        isOk = WriteFile(file, bytes.data() + done, chunk, &written, nullptr) && written > 0;
        done += written;
    }
    isOk = isOk && FlushFileBuffers(file);
    DWORD writeError = GetLastError();
    CloseHandle(file);
    if (!isOk) {
        DeleteFileW(partial.c_str());
        *error = WhyNot("can't write", partial, writeError);
        return false;
    }
    // No MOVEFILE_REPLACE_EXISTING: a sheet that appeared meanwhile stays.
    if (!MoveFileExW(partial.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH)) {
        DWORD moveError = GetLastError();
        DeleteFileW(partial.c_str());
        *alreadyThere = moveError == ERROR_ALREADY_EXISTS || moveError == ERROR_FILE_EXISTS;
        *error = WhyNot("can't create", path, moveError);
        return false;
    }
    return true;
}

KillSheetWrite WriteKillSheetFile(const std::wstring& path, const std::wstring& fallbackFolder,
                                  const std::string& bytes) {
    KillSheetWrite write;
    size_t slash = path.find_last_of(L"\\/");
    // No fallback folder (LOCALAPPDATA unset): only path.
    std::wstring fallback = fallbackFolder.empty() ? std::wstring()
                                                   : fallbackFolder + L"\\" +
                                                         (slash == std::wstring::npos ? path : path.substr(slash + 1));
    for (const std::wstring& existing : {path, fallback}) {
        if (!existing.empty() && IsFile(existing)) {
            write.result = KillSheetResult::AlreadyThere;
            write.path = existing;
            return write;
        }
    }
    bool alreadyThere = false;
    std::string error;
    if (WriteNew(path, bytes, &alreadyThere, &error)) {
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
    for (size_t i = 0; i <= fallbackFolder.size(); i++) {
        if (i == fallbackFolder.size() || fallbackFolder[i] == L'\\' || fallbackFolder[i] == L'/') {
            CreateDirectoryW(fallbackFolder.substr(0, i).c_str(), nullptr);
        }
    }
    std::string fallbackError;
    if (WriteNew(fallback, bytes, &alreadyThere, &fallbackError)) {
        write.result = KillSheetResult::WrittenToFallback;
        write.path = fallback;
        return write;
    }
    if (alreadyThere) {
        write.result = KillSheetResult::AlreadyThere;
        write.path = fallback;
        return write;
    }
    write.error = error;
    return write;
}
