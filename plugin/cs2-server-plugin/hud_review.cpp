#include "hud_review.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "hud_contract.h"
#include "hud_follow.h"
#include "hud_history_store.h"
#include "hud_keyboard.h"
#include "hud_kills.h"
#include "hud_player_key.h"
#include "hud_shot_index.h"
#include "kill_sheet.h"
#include "log.h"
#include "playback_overlay.h"
#include "playback_overlay_state.h"
#include "player_controllers.h"
#include "player_slots.h"
#include "plugin.h"

// --- The camera on one player (hud_follow.h) ---------------------------------------------------------------------

static HudFollow follow;
static bool isFollowTargetSeen = false;
static bool hasLoggedFollowMissing = false;
static int followSpectates = 0;  // camera moves sent since it was last on the target
static std::chrono::steady_clock::time_point followStart;

static void FollowJumpedPlayer(const HudSnapshot& snapshot) {
    if (snapshot.isValid && follow.Choose(HudPlayerKey(snapshot.steamId, snapshot.controllerIndex))) {
        Log("HUD: follow: now player %llu: a jump to their shot", (unsigned long long)follow.Target());
    }
}

static void FollowKillPlayer(uint64_t player) {
    if (follow.Choose(player)) {
        Log("HUD: follow: now player %llu: a jump to their kill", (unsigned long long)follow.Target());
    }
}

// A demo starts: the player hud-launcher names (HUD_FOLLOW_PLAYER, a SteamID64: the Steam account signed in, or the
// one hud-launcher.ini sets), else nobody.
void HudStartFollow() {
    const char* value = getenv(kHudEnvFollowPlayer);
    uint64_t steamId = value != NULL ? strtoull(value, NULL, 10) : 0;
    follow.Start(steamId);
    isFollowTargetSeen = false;
    hasLoggedFollowMissing = false;
    followSpectates = 0;
    followStart = std::chrono::steady_clock::now();
    if (steamId != 0) {
        Log("%s%llu (%s)", kHudLogFollowPlayer, (unsigned long long)steamId, kHudEnvFollowPlayer);
    }
}

void HudUpdateFollow(const HudReviewFrame& frame) {
    if (!follow.IsActive()) {
        return;
    }
    const HudSnapshot& snapshot = frame.snapshot;
    auto now = std::chrono::steady_clock::now();
    HudFollowInput input;
    SpectatedPlayer spectated;
    // A bot has no Steam ID: its key (HudPlayerKey) is still a player, not the free camera.
    input.spectated =
        GetSpectatedPlayer(&spectated) ? HudPlayerKey(spectated.steamId, spectated.controllerEntityIndex) : 0;
    int slot = -1;
    PlayerController controllers[maxPlayerSlots];
    int count = ListPlayerControllers(controllers, maxPlayerSlots);
    for (int i = 0; i < count; i++) {
        if (!controllers[i].isHltv &&
            HudPlayerKey(controllers[i].steamId, controllers[i].entityIndex) == follow.Target()) {
            input.isTargetPresent = true;
            input.isTargetAlive = controllers[i].isAlive;
            slot = controllers[i].entityIndex - 1;
        }
    }
    input.isSeek = frame.isSeek;
    input.canAct = !snapshot.isSkipping;
    input.nowSeconds = std::chrono::duration<double>(now.time_since_epoch()).count();

    if (input.isTargetPresent && !isFollowTargetSeen) {
        isFollowTargetSeen = true;
        Log("%s%llu%s (slot %d)", kHudLogFollowPlayer, (unsigned long long)follow.Target(), kHudLogFollowIsIn, slot);
    } else if (!isFollowTargetSeen && !hasLoggedFollowMissing) {
        // The history file lists everyone in the whole demo: its word counts. Without it, 30 s of not seeing them; a
        // demo recorded on the server can start before everyone has joined (review of 5 Nov 2026), so a file that
        // should come gets 90 s.
        double waited = std::chrono::duration<double>(now - followStart).count();
        double timeout = frame.historyFilePath.empty() ? 30.0 : 90.0;
        bool isMissing =
            frame.historyFile.IsOpen() ? HudFindFilePlayer(frame.historyFile, follow.Target()) < 0 : waited > timeout;
        if (isMissing) {
            hasLoggedFollowMissing = true;
            Log("%s%llu %s; the camera is left as it is", kHudLogFollowPlayer, (unsigned long long)follow.Target(),
                kHudLogFollowIsNotIn);
        }
    }

    switch (follow.Update(input)) {
        case HudFollowEvent::Spectate:
            if (slot >= 0) {
                SpectatePlaybackPlayer(slot);
                followSpectates++;
                // Every attempt while it hasn't worked, but not a line every half second for long.
                if (followSpectates <= 3 || followSpectates % 20 == 0) {
                    Log("HUD: follow: camera to player %llu (slot %d, tick %d)", (unsigned long long)follow.Target(),
                        slot, snapshot.tick);
                }
            }
            break;
        case HudFollowEvent::SwitchedByHand:
            Log("HUD: follow: now player %llu: the camera was moved to them by hand (tick %d)",
                (unsigned long long)follow.Target(), snapshot.tick);
            break;
        case HudFollowEvent::Paused:
            Log("HUD: follow: paused, free camera (tick %d)", snapshot.tick);
            break;
        default:
            break;
    }
    if (input.spectated == follow.Target() && followSpectates > 0) {
        Log("HUD: follow: camera on player %llu (tick %d)", (unsigned long long)follow.Target(), snapshot.tick);
        followSpectates = 0;
    }
}

// --- Bad shots (hud_shot_index.h) --------------------------------------------------------------------------------

// Every player's bad shots in the whole demo, in the file's ticks: indexed on a thread of its own once the history file
// is there (0.3 s for a 60 MB file once it's cached, which it is right after hud-history.exe wrote it), from its own
// handle on the file, so the game thread's reads for the graph aren't touched. Logged by the game thread when done.
struct BadShotIndexJob {
    std::atomic<bool> isDone{false};
    std::atomic<bool> isCancelled{false};
    bool isOk = false;                           // the rest is written before isDone, read after
    std::vector<std::vector<int>> badFileTicks;  // by player row
    // The kills to step through (hud_kills.h), in file ticks, and what their line needs: the kill table and every
    // player's Steam ID, controller index (for a bot) and name. Empty for a file without a kill table.
    bool hasKills = false;
    std::vector<HudKillStop> killStops;
    std::vector<HudFileKill> kills;
    std::vector<uint64_t> playerSteamIds;
    std::vector<int> playerControllers;
    std::vector<std::string> playerNames;
    // The kill sheet (shared/kill_sheet.h), made here and written only when the menu asks for it. Empty without kills.
    std::string sheetBytes;
    double milliseconds = 0.0;
    std::string error;
};
static std::shared_ptr<BadShotIndexJob> badShotJob;
static bool hasLoggedBadShotJob = false;
// The followed player's bad shots in demo ticks, for the row and offset they were made with.
static std::vector<int> badShotTicks;
static int badShotTicksRow = -1;
static int badShotTicksOffset = 0;
// Requests from the mouse handlers (HudRequestBadShotStep, HudRequestShotReplay).
static std::atomic<int> requestedBadShotStep{0};
static std::atomic<int> requestedReplayTick{-1};
// The shot jumped to, while playback is around it: ◁ ▷ step from it, the counter shows it.
static int landedShotTick = -1;
// The landing under way: seek, play into the shot, pause after it (HudLandingTracker).
static HudLandingTracker landing;
static std::chrono::steady_clock::time_point landingStart;

// Kill steps (hud_kills.h): the stops ◁ ▷ go through now, as indexes into the job's killStops with their kill ticks in
// demo ticks; the player whose kills they are with hud_kills_of_player (-1 everyone's), and the offset they were made
// with.
static std::vector<int> killStopIndexes;
static std::vector<int> killTicks;
static int killTicksRow = -2;
static int killTicksOffset = 0;
static size_t killTicksCount = 0;
// The kill landed on, as an index into the job's killStops (-1 none), its landing in demo ticks, and whose eyes the
// camera is in. The kill line shows while playback is around it (HudKeepsLandedKill).
static int landedKill = -1;
static HudLanding landedKillLanding;
static bool isVictimView = false;
// From the kill line's views: 0 the killer's, 1 the victim's, -1 none.
static std::atomic<int> requestedKillView{-1};

// The kill sheet the menu writes: where the launcher said it goes (HUD_KILL_SHEET, next to the demo; LOCALAPPDATA for
// the fallback), and the write under way, on a thread of its own so a slow disk never holds up a frame.
struct KillSheetJob {
    std::atomic<bool> isDone{false};
    KillSheetWrite write;  // written before isDone, read after
};
static std::shared_ptr<KillSheetJob> killSheetJob;
static bool hasReadKillSheetPath = false;
static std::wstring killSheetPath;
static std::wstring killSheetFallback;
static std::atomic<bool> requestedKillSheet{false};
// How the last press went; Ready before the first.
static HudKillSheetState killSheetState = HudKillSheetState::Ready;

// The menu's row for this frame, and a press since the last. isIndexed: the index job is done and went well.
static void UpdateKillSheet(bool isIndexed, HudPanelFrame& panel) {
    if (!hasReadKillSheetPath) {
        hasReadKillSheetPath = true;
        std::wstring name(kHudEnvKillSheet, kHudEnvKillSheet + sizeof(kHudEnvKillSheet) - 1);
        const wchar_t* path = _wgetenv(name.c_str());
        const wchar_t* localAppData = _wgetenv(L"LOCALAPPDATA");
        killSheetPath = path != nullptr ? path : L"";
        killSheetFallback = localAppData != nullptr && localAppData[0] != L'\0' ? KillSheetFallbackFolder(localAppData)
                                                                                : std::wstring();
        if (killSheetPath.empty()) {
            Log("HUD: no kill sheet path from the launcher: the menu can't write one");
        }
    }
    const BadShotIndexJob* job = badShotJob.get();
    bool canWrite = !killSheetPath.empty() && isIndexed && job->hasKills && !job->sheetBytes.empty();

    if (killSheetJob != nullptr && killSheetJob->isDone) {
        const KillSheetWrite& write = killSheetJob->write;
        std::string where = KillSheetUtf8(write.path);
        size_t kills = job != nullptr ? job->killStops.size() : 0;
        switch (write.result) {
            case KillSheetResult::Written:
                killSheetState = HudKillSheetState::Written;
                Log("%s%s (%zu kills)", kHudLogKillSheetWritten, where.c_str(), kills);
                break;
            case KillSheetResult::WrittenToFallback:
                killSheetState = HudKillSheetState::WrittenToAppData;
                Log("%s%s (%zu kills; the demo's folder can't be written)", kHudLogKillSheetWritten, where.c_str(),
                    kills);
                break;
            case KillSheetResult::AlreadyThere:
                killSheetState = HudKillSheetState::AlreadyThere;
                Log("%s%s", kHudLogKillSheetKept, where.c_str());
                break;
            default:
                killSheetState = HudKillSheetState::Failed;
                Log("%s%s", kHudLogKillSheetFailed, write.error.c_str());
                break;
        }
        killSheetJob = nullptr;
    }

    if (requestedKillSheet.exchange(false)) {
        if (!canWrite) {
            Log("HUD: no kill sheet to write (%s)", killSheetPath.empty() ? "no path from the launcher"
                                                    : !isIndexed          ? "the demo isn't indexed yet"
                                                                          : "the history file has no kills");
        } else if (killSheetJob == nullptr) {
            auto write = std::make_shared<KillSheetJob>();
            killSheetJob = write;
            std::shared_ptr<BadShotIndexJob> index = badShotJob;
            std::wstring path = killSheetPath;
            std::wstring fallback = killSheetFallback;
            std::thread([write, index, path, fallback]() {
                try {
                    write->write = WriteKillSheetFile(path, fallback, index->sheetBytes);
                } catch (const std::exception& exception) {
                    write->write.result = KillSheetResult::Failed;
                    write->write.error = exception.what();
                }
                write->isDone = true;
            }).detach();
            Log("HUD: writing the kill sheet: %s", KillSheetUtf8(path).c_str());
        }
    }

    panel.killSheet = !canWrite                 ? HudKillSheetState::Unavailable
                      : killSheetJob != nullptr ? HudKillSheetState::Writing
                                                : killSheetState;
}

static void StartBadShotIndex(const std::string& path) {
    auto job = std::make_shared<BadShotIndexJob>();
    badShotJob = job;
    hasLoggedBadShotJob = false;
    std::thread([job, path]() {
        auto start = std::chrono::steady_clock::now();
        try {
            HudHistoryFile file;
            std::string error;
            if (!file.Open(path.c_str(), &error)) {
                job->error = error;
            } else {
                job->badFileTicks.resize((size_t)file.PlayerCount());
                bool isOk = true;
                // Every player's, kept for the kill sheet's verdicts.
                std::vector<std::vector<HudIndexedBurst>> allBursts((size_t)file.PlayerCount());
                for (int player = 0; player < file.PlayerCount() && !job->isCancelled; player++) {
                    std::vector<HudIndexedBurst>& bursts = allBursts[(size_t)player];
                    if (!HudIndexBursts(file, player, &bursts)) {
                        job->error = "can't be read";
                        isOk = false;
                        break;
                    }
                    for (const HudIndexedBurst& burst : bursts) {
                        // Warmup and the time before the first round aren't the match (as the shot report counts).
                        if (HudIsBadShot(burst.verdict) && burst.isInMatch) {
                            job->badFileTicks[(size_t)player].push_back(burst.fileTick);
                        }
                    }
                }
                // The kills: where each fight started, from the killers' shots.
                std::vector<std::vector<int>> shotTicks;
                if (isOk && file.HasKillTable() && HudPlayerShotTicks(file, &shotTicks)) {
                    job->killStops = HudKillStops(file, shotTicks);
                    job->kills = file.Kills();
                    for (int player = 0; player < file.PlayerCount(); player++) {
                        job->playerSteamIds.push_back(file.PlayerSteamId(player));
                        job->playerControllers.push_back(file.PlayerControllerIndex(player));
                        job->playerNames.push_back(file.PlayerName(player));
                    }
                    job->hasKills = true;
                    job->sheetBytes = XlsxWorkbook(KillSheetFor(file, HudReviewKills(file, job->killStops, allBursts)));
                }
                job->isOk = isOk && !job->isCancelled;
            }
        } catch (const std::exception& exception) {
            job->error = exception.what();
            job->isOk = false;
        }
        job->milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        job->isDone = true;
    }).detach();
}

// Plays into the shot at this demo tick from 1.5 s before, at 1x at most (at 2x or 4x the panel can't judge it), and
// pauses 0.5 s after it (UpdateLanding), with the camera on the player on screen. tick: the tick on screen.
static void LandOnShot(const HudSnapshot& snapshot, int shotTick, int tick) {
    landing.Start(shotTick, tick);
    const HudLanding& target = landing.Landing();
    QueueSeek(target.seekTick, snapshot.isValid ? snapshot.steamId : 0);
    bool isFast = snapshot.timeScale > 1.f;
    if (isFast) {
        QueueEngineCommand("demo_timescale 1");
    }
    QueueEngineCommand("demo_resume");
    landedShotTick = shotTick;
    landedKill = -1;  // a click on a shot leaves the kill landed on
    isVictimView = false;
    landingStart = std::chrono::steady_clock::now();
    Log("HUD: landing on the shot at tick %d: playing from tick %d%s, pausing at tick %d", shotTick, target.seekTick,
        isFast ? " at 1x" : "", target.pauseTick);
    FollowJumpedPlayer(snapshot);
}

// The landing's pause, once playback has come through the lead-in to the pause tick. Dropped when playback goes
// elsewhere (a seek of the user's) or the seek never lands.
static void UpdateLanding(const HudReviewFrame& frame, int tick) {
    const HudSnapshot& snapshot = frame.snapshot;
    double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - landingStart).count();
    int landingPauseTick = landing.Landing().pauseTick;
    switch (landing.Update(tick, frame.isSeek, snapshot.isSkipping, snapshot.isPaused, seconds)) {
        case HudLandingStep::Pause:
            QueueEngineCommand("demo_pause");
            Log("HUD: landed: paused at tick %d, %d ticks after the shot at tick %d", tick, tick - landing.ShotTick(),
                landing.ShotTick());
            break;
        case HudLandingStep::Dropped:
            Log("HUD: landing dropped at tick %d: playback went elsewhere", tick);
            break;
        case HudLandingStep::TimedOut:
            Log("HUD: landing dropped: playback didn't reach tick %d", landingPauseTick);
            break;
        default:
            break;
    }
}

// Plays the kill's fight from its landing (hud_kills.h), at 1x at most, with the camera on the killer or the victim,
// and pauses after the kill (UpdateLanding). offset: file tick = demo tick + offset.
static void LandOnKill(const HudSnapshot& snapshot, int stopIndex, bool isVictim, int tick, int offset) {
    const BadShotIndexJob& job = *badShotJob;
    const HudKillStop& stop = job.killStops[(size_t)stopIndex];
    HudLanding target;
    target.seekTick = stop.landing.seekTick - offset > 0 ? stop.landing.seekTick - offset : 0;
    target.pauseTick = stop.landing.pauseTick - offset;
    int killTick = stop.killTick - offset;
    landing.Start(target, killTick, tick);
    int player = isVictim ? stop.victim : stop.killer;
    bool isKnown = player >= 0 && player < (int)job.playerSteamIds.size();
    uint64_t steamId = isKnown ? job.playerSteamIds[(size_t)player] : 0;
    int controller = isKnown ? job.playerControllers[(size_t)player] : 0;
    // The seek puts the camera on them once it lands (a bot, without a Steam ID, through the follow only).
    QueueSeek(target.seekTick, steamId);
    bool isFast = snapshot.timeScale > 1.f;
    if (isFast) {
        QueueEngineCommand("demo_timescale 1");
    }
    QueueEngineCommand("demo_resume");
    landedShotTick = -1;
    landedKill = stopIndex;
    landedKillLanding = target;
    isVictimView = isVictim;
    landingStart = std::chrono::steady_clock::now();
    auto name = [&](int row) {
        return row >= 0 && row < (int)job.playerNames.size() ? job.playerNames[(size_t)row].c_str() : "?";
    };
    Log("HUD: landing on kill %d at tick %d (%s > %s): playing from tick %d%s in the %s's eyes, pausing at tick %d",
        stop.number, killTick, name(stop.killer), name(stop.victim), target.seekTick, isFast ? " at 1x" : "",
        isVictim ? "victim" : "killer", target.pauseTick);
    if (isKnown) {
        FollowKillPlayer(HudPlayerKey(steamId, controller));
    }
}

// The kill steps' counter, the ◁ ▷ requests and the kill line, for this frame. isReady: the file is indexed and lined
// up with the demo (offset: file tick = demo tick + offset).
static void UpdateKillSteps(const HudReviewFrame& frame, HudPanelFrame& panel, int tick, bool isReady, int offset) {
    const HudSnapshot& snapshot = frame.snapshot;
    const BadShotIndexJob* job = badShotJob.get();
    bool hasKills = isReady && job != nullptr && job->hasKills;
    if (landedKill >= 0 && (!hasKills || !HudKeepsLandedKill(landedKillLanding, tick, landing.IsActive()) ||
                            landedKill >= (int)job->killStops.size())) {
        landedKill = -1;
        isVictimView = false;
    }

    if (hasKills) {
        // hud_kills_of_player: the player on screen's kills; while on one of them, still theirs in the victim's eyes.
        int row = -1;
        if (HudAreKillsOfPlayerOnly()) {
            row = landedKill >= 0 ? job->killStops[(size_t)landedKill].killer
                                  : frame.historyFile.FindPlayer(snapshot.steamId, snapshot.controllerIndex);
        }
        if (row != killTicksRow || offset != killTicksOffset || killTicksCount != job->killStops.size()) {
            killStopIndexes.clear();
            killTicks.clear();
            for (size_t i = 0; i < job->killStops.size(); i++) {
                const HudKillStop& stop = job->killStops[i];
                if (row < 0 || stop.killer == row) {
                    killStopIndexes.push_back((int)i);
                    killTicks.push_back(stop.killTick - offset);
                }
            }
            killTicksRow = row;
            killTicksOffset = offset;
            killTicksCount = job->killStops.size();
        }
    }
    int landedPosition = -1;
    for (size_t i = 0; i < killStopIndexes.size() && landedKill >= 0; i++) {
        if (killStopIndexes[i] == landedKill) {
            landedPosition = (int)i;
        }
    }
    if (hasKills) {
        panel.badShotState = HudBadShotState::Ready;
        panel.badShotCount = (int)killTicks.size();
        panel.badShotPosition = HudKillPosition(killTicks, tick, landedPosition);
        panel.hasPreviousBadShot = HudPreviousKill(killTicks, tick, landedPosition) >= 0;
        panel.hasNextBadShot = HudNextKill(killTicks, tick, landedPosition) >= 0;
    }

    int step = requestedBadShotStep.exchange(0);
    if (step != 0) {
        int target = !hasKills  ? -1
                     : step > 0 ? HudNextKill(killTicks, tick, landedPosition)
                                : HudPreviousKill(killTicks, tick, landedPosition);
        if (target >= 0) {
            LandOnKill(snapshot, killStopIndexes[(size_t)target], false, tick, offset);
        } else {
            Log("HUD: no %s kill to go to (%s)", step > 0 ? "next" : "previous",
                hasKills  ? "none that way"
                : isReady ? "the history file has no kills"
                          : "not indexed or lined up yet");
        }
    }
    int view = requestedKillView.exchange(-1);
    if (view >= 0) {
        if (hasKills && landedKill >= 0) {
            LandOnKill(snapshot, landedKill, view == 1, tick, offset);
        } else {
            Log("HUD: %s view pressed with no kill landed on", view == 1 ? "victim" : "killer");
        }
    }

    if (hasKills && landedKill >= 0) {
        const HudKillStop& stop = job->killStops[(size_t)landedKill];
        const HudFileKill& kill = job->kills[(size_t)stop.index];
        char clock[16];
        HudFormatRoundClock(kill, clock, sizeof(clock));
        snprintf(panel.killLineLeft, sizeof(panel.killLineLeft), "R%d%s%s", kill.round, clock[0] != '\0' ? " " : "",
                 clock);
        auto name = [&](int row) {
            return row >= 0 && row < (int)job->playerNames.size() ? job->playerNames[(size_t)row].c_str() : "?";
        };
        snprintf(panel.killKiller, sizeof(panel.killKiller), "%s", name(stop.killer));
        snprintf(panel.killVictim, sizeof(panel.killVictim), "%s", name(stop.victim));
        std::string notes = HudKillNotes(kill);
        snprintf(panel.killLineRight, sizeof(panel.killLineRight), "%s%s%s", HudKillWeaponName(kill).c_str(),
                 notes.empty() ? "" : " \xC2\xB7 ", notes.c_str());
        panel.hasKillLine = true;
        panel.isVictimView = isVictimView;
    }
}

// The counter and the ◁ ▷ buttons' state for this frame, and what the mouse asked for since the last.
void HudUpdateReview(const HudReviewFrame& frame, HudPanelFrame& panel) {
    const HudSnapshot& snapshot = frame.snapshot;
    int tick = snapshot.tick;
    bool isKills = HudGetStepMode() == HudStepMode::Kills;
    panel.isKillSteps = isKills;
    panel.hasKillLine = false;
    panel.isVictimView = false;
    panel.badShotState = frame.historyFilePath.empty() ? HudBadShotState::NoFile : HudBadShotState::NotReady;
    panel.badShotCount = 0;
    panel.badShotPosition = 0;
    panel.hasPreviousBadShot = false;
    panel.hasNextBadShot = false;

    if (frame.historyFile.IsOpen() && badShotJob == nullptr) {
        StartBadShotIndex(frame.historyFilePath);
    }
    bool isIndexed = badShotJob != nullptr && badShotJob->isDone && badShotJob->isOk;
    if (badShotJob != nullptr && badShotJob->isDone && !hasLoggedBadShotJob) {
        hasLoggedBadShotJob = true;
        size_t total = 0;
        for (const std::vector<int>& ticks : badShotJob->badFileTicks) {
            total += ticks.size();
        }
        if (isIndexed) {
            Log("%s in %.0f ms: %zu in the file's %zu players", kHudLogBadShotsIndexed, badShotJob->milliseconds, total,
                badShotJob->badFileTicks.size());
            if (badShotJob->hasKills) {
                Log("%s%zu to step through", kHudLogKillsIndexed, badShotJob->killStops.size());
            } else {
                Log("HUD: kills not indexed: the history file has no kill table");
            }
        } else {
            Log("HUD: bad shots not indexed: %s", badShotJob->error.c_str());
        }
    }

    UpdateKillSheet(isIndexed, panel);

    // The shot landed on stays the counter's while playback is around it.
    if (!HudKeepsLandedShot(landedShotTick, tick, landing.IsActive())) {
        landedShotTick = -1;
    }

    int offset = 0;
    bool isReady = isIndexed && snapshot.isValid && frame.fileOffset(tick, &offset);
    if (isKills) {
        UpdateKillSteps(frame, panel, tick, isReady, offset);
    } else {
        // Stepping through bad shots again: a kill landed on isn't the counter's any more.
        landedKill = -1;
        isVictimView = false;
        requestedKillView = -1;
    }
    if (isReady && !isKills) {
        int row = frame.historyFile.FindPlayer(snapshot.steamId, snapshot.controllerIndex);
        if (row != badShotTicksRow || offset != badShotTicksOffset) {
            badShotTicks.clear();
            if (row >= 0 && row < (int)badShotJob->badFileTicks.size()) {
                for (int fileTick : badShotJob->badFileTicks[(size_t)row]) {
                    badShotTicks.push_back(fileTick - offset);  // file tick = demo tick + offset
                }
            }
            badShotTicksRow = row;
            badShotTicksOffset = offset;
        }
        panel.badShotState = HudBadShotState::Ready;
        panel.badShotCount = (int)badShotTicks.size();
        panel.badShotPosition = HudBadShotPosition(badShotTicks, tick, landedShotTick);
        panel.hasPreviousBadShot = HudPreviousBadShot(badShotTicks, tick, landedShotTick) >= 0;
        panel.hasNextBadShot = HudNextBadShot(badShotTicks, tick, landedShotTick) >= 0;
    }

    int step = isKills ? 0 : requestedBadShotStep.exchange(0);
    if (step != 0) {
        int target = !isReady   ? -1
                     : step > 0 ? HudNextBadShot(badShotTicks, tick, landedShotTick)
                                : HudPreviousBadShot(badShotTicks, tick, landedShotTick);
        if (target >= 0) {
            LandOnShot(snapshot, target, tick);
        } else {
            Log("HUD: no %s bad shot to go to (%s)", step > 0 ? "next" : "previous",
                isReady ? "none that way" : "not indexed or lined up yet");
        }
    }
    int replayTick = requestedReplayTick.exchange(-1);
    if (replayTick >= 0) {
        LandOnShot(snapshot, replayTick, tick);
    }
    UpdateLanding(frame, tick);
    // Paused where the jump landed: the shot row stays on that shot (HudLandedBurst).
    panel.landedShotTick = landedShotTick >= 0 && !landing.IsActive() && snapshot.isPaused ? landedShotTick : -1;
}

void HudRequestBadShotStep(int direction) { requestedBadShotStep = direction > 0 ? 1 : -1; }

void HudRequestShotReplay(int demoTick) { requestedReplayTick = demoTick; }

void HudRequestKillView(bool isVictim) { requestedKillView = isVictim ? 1 : 0; }

void HudRequestKillSheet() { requestedKillSheet = true; }

void HudReviewOnDemoStop() {
    landedShotTick = -1;
    landing.Stop();
    badShotTicksRow = -1;
    landedKill = -1;
    isVictimView = false;
    killTicksRow = -2;
    killTicksCount = 0;
}
