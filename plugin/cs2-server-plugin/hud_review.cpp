#include "hud_review.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "hud_contract.h"
#include "hud_follow.h"
#include "hud_history_store.h"
#include "hud_kill_sheet.h"
#include "hud_kills.h"
#include "hud_playback.h"
#include "hud_player_key.h"
#include "hud_settings.h"
#include "hud_shot_index.h"
#include "kill_sheet.h"
#include "log.h"
#include "playback_overlay.h"
#include "playback_overlay_state.h"
#include "player_controllers.h"
#include "player_slots.h"
#include "plugin.h"
#include "win_files.h"

static HudFollow follow;
static bool isFollowTargetSeen = false;
static bool hasLoggedFollowMissing = false;
static int followSpectates = 0;
static std::chrono::steady_clock::time_point followStart;
static constexpr double kFollowWaitSeconds = 30.0;
static constexpr double kFollowWaitForFileSeconds = 90.0;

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
        double waited = std::chrono::duration<double>(now - followStart).count();
        double timeout = frame.historyFilePath.empty() ? kFollowWaitSeconds : kFollowWaitForFileSeconds;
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

struct BadShotIndexJob {
    std::atomic<bool> isDone{false};
    bool isOk = false;
    std::vector<std::vector<int>> badFileTicks;
    bool hasKills = false;
    std::vector<HudKillStop> killStops;
    std::vector<HudFileKill> kills;
    std::vector<uint64_t> playerSteamIds;
    std::vector<int> playerControllers;
    std::vector<std::string> playerNames;
    std::string sheetBytes;
    double milliseconds = 0.0;
    std::string error;

    const char* PlayerName(int row) const {
        return row >= 0 && row < (int)playerNames.size() ? playerNames[(size_t)row].c_str() : "?";
    }
};
static std::shared_ptr<BadShotIndexJob> badShotJob;
static bool hasLoggedBadShotJob = false;
static std::vector<int> badShotTicks;
static int badShotTicksRow = -1;
static int badShotTicksOffset = 0;
static std::atomic<int> requestedBadShotStep{0};
static std::atomic<int> requestedTickStep{0};
static std::atomic<int> requestedReplayTick{-1};
static int landedShotTick = -1;
static HudLandingTracker landing;
static std::chrono::steady_clock::time_point landingStart;

static std::vector<int> killStopIndexes;
static std::vector<int> killTicks;
static std::optional<int> killTicksRow;
static int killTicksOffset = 0;
static size_t killTicksCount = 0;
static int landedKill = -1;
static HudLanding landedKillLanding;
static bool isVictimView = false;
static std::atomic<int> requestedKillView{-1};

struct KillSheetJob {
    std::atomic<bool> isDone{false};
    KillSheetWrite write;
};
static std::shared_ptr<KillSheetJob> killSheetJob;
static bool hasReadKillSheetPath = false;
static std::wstring killSheetPath;
static std::wstring killSheetFallback;
static std::atomic<bool> requestedKillSheet{false};
static HudKillSheetState killSheetState = HudKillSheetState::Ready;

static void UpdateKillSheet(bool isIndexed, HudPanelFrame& panel) {
    if (!hasReadKillSheetPath) {
        hasReadKillSheetPath = true;
        killSheetPath = GetEnv(Widen(kHudEnvKillSheet).c_str());
        killSheetFallback = KillSheetFallbackFolder(HudDataFolder());
        if (killSheetPath.empty()) {
            Log("HUD: no kill sheet path from the launcher: the menu can't write one");
        }
    }
    const BadShotIndexJob* job = badShotJob.get();
    bool canWrite = !killSheetPath.empty() && isIndexed && job->hasKills && !job->sheetBytes.empty();

    if (killSheetJob != nullptr && killSheetJob->isDone) {
        const KillSheetWrite& write = killSheetJob->write;
        std::string where = Narrow(write.path);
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
            Log("HUD: writing the kill sheet: %s", Narrow(path).c_str());
        }
    }

    panel.killSheet = !canWrite                 ? HudKillSheetState::Unavailable
                      : killSheetJob != nullptr ? HudKillSheetState::Writing
                                                : killSheetState;
}

static void StartBadShotIndex(const std::wstring& path) {
    auto job = std::make_shared<BadShotIndexJob>();
    badShotJob = job;
    hasLoggedBadShotJob = false;
    std::thread([job, path]() {
        auto start = std::chrono::steady_clock::now();
        try {
            HudHistoryFile file;
            HudFileReview review;
            if (file.Open(path.c_str(), &job->error) && HudReviewFile(file, &review, &job->error)) {
                job->badFileTicks.resize(review.bursts.size());
                for (size_t player = 0; player < review.bursts.size(); player++) {
                    for (const HudIndexedBurst& burst : review.bursts[player]) {
                        if (HudIsBadShot(burst.verdict) && burst.isInMatch) {
                            job->badFileTicks[player].push_back(burst.tick);
                        }
                    }
                }
                if (review.hasKills) {
                    job->hasKills = true;
                    job->killStops = review.killStops;
                    job->kills = file.Kills();
                    for (int player = 0; player < file.PlayerCount(); player++) {
                        job->playerSteamIds.push_back(file.PlayerSteamId(player));
                        job->playerControllers.push_back(file.PlayerControllerIndex(player));
                        job->playerNames.push_back(file.PlayerName(player));
                    }
                    job->sheetBytes = XlsxWorkbook(KillSheetFor(file, review));
                }
                job->isOk = true;
            }
        } catch (const std::exception& exception) {
            job->error = exception.what();
            job->isOk = false;
        }
        job->milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        job->isDone = true;
    }).detach();
}

bool HudResumeAtMostRealTime(float timeScale) {
    bool isFast = timeScale > 1.f;
    if (isFast) {
        QueueEngineCommand("demo_timescale 1");
    }
    QueueEngineCommand("demo_resume");
    return isFast;
}

static void LandOnShot(const HudSnapshot& snapshot, int shotTick, int tick) {
    landing.Start(shotTick, tick);
    const HudLanding& target = landing.Landing();
    QueueSeek(target.seekTick, snapshot.isValid ? snapshot.steamId : 0);
    bool isFast = HudResumeAtMostRealTime(snapshot.timeScale);
    landedShotTick = shotTick;
    landedKill = -1;
    isVictimView = false;
    landingStart = std::chrono::steady_clock::now();
    Log("HUD: landing on the shot at tick %d: playing from tick %d%s, pausing at tick %d", shotTick, target.seekTick,
        isFast ? " at 1x" : "", target.pauseTick);
    FollowJumpedPlayer(snapshot);
}

static HudTickStepper tickStepper;
static int tickStepLead = 0;
static uint64_t tickStepSteamId = 0;

static double NowSeconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

static void RunStepOrder(const HudStepOrder& order) {
    char command[64];
    switch (order.command) {
        case HudStepCommand::StepOne:
            QueueEngineCommand("demo_step_tick");
            break;
        case HudStepCommand::PauseAt:
            if (order.resumesFirst) {
                QueueEngineCommand("demo_resume");
            }
            // CS2 counts this tick as the server did.
            snprintf(command, sizeof(command), "demo_pauseatservertick %d", order.tick + tickStepLead);
            QueueEngineCommand(command);
            break;
        case HudStepCommand::Seek:
            if (order.pausesFirst) {
                QueueEngineCommand("demo_pause");
            }
            QueueSeek(order.tick, tickStepSteamId);
            break;
        default:
            break;
    }
}

static void StepTick(const HudReviewFrame& frame, int tick, int direction) {
    const HudSnapshot& snapshot = frame.snapshot;
    landing.Stop();
    int lead = 0;
    bool hasLead = frame.shownLead(tick, &lead);
    tickStepLead = lead;
    tickStepSteamId = snapshot.isValid ? snapshot.steamId : 0;
    HudStepOrder order = tickStepper.Press(direction, tick, snapshot.isPaused, hasLead, NowSeconds());
    RunStepOrder(order);
    const char* how = order.command == HudStepCommand::StepOne   ? "CS2's own step, tick"
                      : order.command == HudStepCommand::PauseAt ? "pausing on tick"
                      : order.command == HudStepCommand::Seek    ? "seeking to tick"
                                                                 : "nothing to do, tick";
    int shown = order.command == HudStepCommand::PauseAt || order.command == HudStepCommand::Seek ? order.tick : tick;
    Log("HUD: tick step %s from tick %d: %s %d%s", direction > 0 ? "forward" : "back", tick, how, shown,
        hasLead ? "" : " (server tick unknown)");
}

static void UpdateTickStep(const HudSnapshot& snapshot, int tick) {
    HudStepOrder order = tickStepper.Update(tick, snapshot.isPaused, snapshot.isSkipping, NowSeconds());
    if (order.command != HudStepCommand::None) {
        RunStepOrder(order);
        Log("HUD: tick step: seek landed at tick %d, playing on to tick %d", tick, order.tick);
    }
}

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

static void LandOnKill(const HudSnapshot& snapshot, int stopIndex, bool isVictim, int tick, int offset) {
    const BadShotIndexJob& job = *badShotJob;
    const HudKillStop& stop = job.killStops[(size_t)stopIndex];
    HudLanding target;
    target.seekTick = stop.landing.seekTick - offset > 0 ? stop.landing.seekTick - offset : 0;
    target.pauseTick = stop.landing.pauseTick - offset;
    int killTick = stop.killFileTick - offset;
    landing.Start(target, killTick, tick);
    int player = isVictim ? stop.victim : stop.killer;
    bool isKnown = player >= 0 && player < (int)job.playerSteamIds.size();
    uint64_t steamId = isKnown ? job.playerSteamIds[(size_t)player] : 0;
    int controller = isKnown ? job.playerControllers[(size_t)player] : 0;
    QueueSeek(target.seekTick, steamId);
    bool isFast = HudResumeAtMostRealTime(snapshot.timeScale);
    landedShotTick = -1;
    landedKill = stopIndex;
    landedKillLanding = target;
    isVictimView = isVictim;
    landingStart = std::chrono::steady_clock::now();
    Log("HUD: landing on kill %d at tick %d (%s > %s): playing from tick %d%s in the %s's eyes, pausing at tick %d",
        stop.number, killTick, job.PlayerName(stop.killer), job.PlayerName(stop.victim), target.seekTick,
        isFast ? " at 1x" : "", isVictim ? "victim" : "killer", target.pauseTick);
    if (isKnown) {
        FollowKillPlayer(HudPlayerKey(steamId, controller));
    }
}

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
        int row = -1;
        if (HudIsOn(HudToggle::KillsOfPlayer)) {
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
                    killTicks.push_back(stop.killFileTick - offset);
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
        HudFormatKillLine(kill, panel.killLineLeft, sizeof(panel.killLineLeft), panel.killLineRight,
                          sizeof(panel.killLineRight));
        snprintf(panel.killKiller, sizeof(panel.killKiller), "%s", job->PlayerName(stop.killer));
        snprintf(panel.killVictim, sizeof(panel.killVictim), "%s", job->PlayerName(stop.victim));
        panel.hasKillLine = true;
        panel.isVictimView = isVictimView;
    }
}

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

    if (!HudKeepsLandedShot(landedShotTick, tick, landing.IsActive())) {
        landedShotTick = -1;
    }

    int offset = 0;
    bool isReady = isIndexed && snapshot.isValid && frame.fileOffset(tick, &offset);
    if (isKills) {
        UpdateKillSteps(frame, panel, tick, isReady, offset);
    } else {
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
                    badShotTicks.push_back(fileTick - offset);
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
    int tickStep = requestedTickStep.exchange(0);
    if (tickStep != 0) {
        StepTick(frame, tick, tickStep);
    }
    UpdateTickStep(snapshot, tick);
    UpdateLanding(frame, tick);
    panel.landedShotTick = landedShotTick >= 0 && !landing.IsActive() && snapshot.isPaused ? landedShotTick : -1;
}

void HudRequestBadShotStep(int direction) { requestedBadShotStep = direction > 0 ? 1 : -1; }

void HudRequestTickStep(int direction) { requestedTickStep = direction > 0 ? 1 : -1; }

void HudRequestShotReplay(int demoTick) { requestedReplayTick = demoTick; }

void HudRequestKillView(bool isVictim) { requestedKillView = isVictim ? 1 : 0; }

void HudRequestKillSheet() { requestedKillSheet = true; }

void HudReviewOnDemoStop() {
    landedShotTick = -1;
    landing.Stop();
    tickStepper.Reset();
    badShotTicksRow = -1;
    landedKill = -1;
    isVictimView = false;
    killTicksRow.reset();
    killTicksCount = 0;
}
