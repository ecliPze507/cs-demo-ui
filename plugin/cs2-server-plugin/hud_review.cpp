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
#include "hud_keys.h"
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

static void FollowJumpedPlayer(const HudFrameReading& snapshot) {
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
    const HudFrameReading& snapshot = frame.snapshot;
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

struct ReviewJob {
    std::atomic<bool> isDone{false};
    bool isOk = false;
    std::vector<std::vector<int>> badShotFileTicks;
    bool hasKills = false;
    std::vector<HudKillStop> killStops;
    std::vector<HudFilePlayer> players;
    std::string sheetBytes;
    double milliseconds = 0.0;
    std::string error;

    const char* PlayerName(int row) const {
        return row >= 0 && row < (int)players.size() ? players[(size_t)row].name.c_str() : "?";
    }
};
static std::shared_ptr<ReviewJob> reviewJob;
static bool hasLoggedReview = false;

struct ReviewStepKey {
    int row;
    int offset;
    size_t sourceCount;

    bool operator==(const ReviewStepKey& other) const {
        return row == other.row && offset == other.offset && sourceCount == other.sourceCount;
    }
    bool operator!=(const ReviewStepKey& other) const { return !(*this == other); }
};

struct ReviewStepList {
    std::optional<ReviewStepKey> key;
    std::vector<int> ticks;
    std::vector<int> stopIndexes;
};
static ReviewStepList badShotSteps;
static std::atomic<int> requestedStep{0};
static std::atomic<int> requestedTickStep{0};
static std::atomic<int> requestedReplayTick{-1};
static int landedShotTick = -1;
static HudLandingTracker landing;
static std::chrono::steady_clock::time_point landingStart;

static ReviewStepList killSteps;
static int landedKill = -1;
static HudLanding landedKillLanding;
static bool isVictimView = false;
static std::atomic<int> requestedKillView{-1};

constexpr int kSeenShotLookTicks = 32;
struct SeenShot {
    int kill = -1;
    bool isKnown = false;
    float latencyTicks = 0.f;
    float speed = 0.f;
};
static SeenShot seenShot;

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
    const ReviewJob* job = reviewJob.get();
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
                killSheetState = HudKillSheetState::WrittenToFallback;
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
            std::shared_ptr<ReviewJob> index = reviewJob;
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

static void StartReview(const std::wstring& path) {
    auto job = std::make_shared<ReviewJob>();
    reviewJob = job;
    hasLoggedReview = false;
    std::thread([job, path]() {
        auto start = std::chrono::steady_clock::now();
        try {
            HudHistoryFile file;
            HudFileReview review;
            if (file.Open(path.c_str(), &job->error) && HudReviewFile(file, &review, &job->error)) {
                job->badShotFileTicks.resize(review.bursts.size());
                for (size_t player = 0; player < review.bursts.size(); player++) {
                    job->badShotFileTicks[player] =
                        HudDuelBadShotTicks(review.bursts[player], file.Kills(), (int)player, file.TickInterval());
                }
                if (review.hasKills) {
                    job->hasKills = true;
                    job->killStops = review.killStops;
                    job->players = file.Players();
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

static void LandOnShotOf(uint64_t steamId, float timeScale, int shotTick, int tick) {
    landing.Start(shotTick, tick);
    const HudLanding& target = landing.Landing();
    QueueSeek(target.seekTick, steamId);
    bool isFast = HudResumeAtMostRealTime(timeScale);
    landedShotTick = shotTick;
    landedKill = -1;
    isVictimView = false;
    landingStart = std::chrono::steady_clock::now();
    Log("HUD: landing on the shot at tick %d: playing from tick %d%s, pausing at tick %d", shotTick, target.seekTick,
        isFast ? " at 1x" : "", target.pauseTick);
}

static void LandOnShot(const HudFrameReading& snapshot, int shotTick, int tick) {
    LandOnShotOf(snapshot.isValid ? snapshot.steamId : 0, snapshot.timeScale, shotTick, tick);
    FollowJumpedPlayer(snapshot);
}

// A shot the launcher asked for: kHudEnvStartShot when the game starts, later the file named by kHudEnvJumpFile,
// which is deleted once read.
static bool hasReadShotEnv = false;
static std::wstring jumpFile;
static std::chrono::steady_clock::time_point jumpFilePolled;
static constexpr double kJumpFilePollSeconds = 0.25;
static std::optional<HudShotRequest> wantedShot;
static std::chrono::steady_clock::time_point wantedShotSince;
static constexpr double kWantedShotWaitSeconds = 300.0;

static void WantShot(HudShotRequest request, const char* source) {
    if (request.steamId == 0) {
        const char* followed = getenv(kHudEnvFollowPlayer);
        request.steamId = followed != NULL ? strtoull(followed, NULL, 10) : 0;
    }
    wantedShot = request;
    wantedShotSince = std::chrono::steady_clock::now();
    Log("HUD: shot asked for (%s): file tick %d, player %llu", source, request.fileTick,
        (unsigned long long)request.steamId);
}

static void ReadWantedShot() {
    auto now = std::chrono::steady_clock::now();
    HudShotRequest request;
    if (!hasReadShotEnv) {
        hasReadShotEnv = true;
        jumpFile = GetEnv(Widen(kHudEnvJumpFile).c_str());
        const char* start = getenv(kHudEnvStartShot);
        if (start != NULL && start[0] != '\0') {
            if (HudParseShotRequest(start, &request)) {
                WantShot(request, kHudEnvStartShot);
            } else {
                Log("HUD: %s isn't a tick: %s", kHudEnvStartShot, start);
            }
        }
    }
    if (jumpFile.empty() || std::chrono::duration<double>(now - jumpFilePolled).count() < kJumpFilePollSeconds) {
        return;
    }
    jumpFilePolled = now;
    FILE* file = nullptr;
    if (_wfopen_s(&file, jumpFile.c_str(), L"rb") != 0 || file == nullptr) {
        return;
    }
    char text[64] = {};
    size_t read = fread(text, 1, sizeof(text) - 1, file);
    fclose(file);
    if (_wremove(jumpFile.c_str()) != 0) {
        Log("HUD: the jump file can't be deleted, so it isn't read again");
        jumpFile.clear();
    }
    if (HudParseShotRequest(std::string(text, read), &request)) {
        WantShot(request, kHudEnvJumpFile);
    } else {
        Log("HUD: the jump file doesn't hold a shot");
    }
}

static void LandOnWantedShot(const HudReviewFrame& frame, int tick, int offset) {
    HudShotRequest wanted = *wantedShot;
    wantedShot.reset();
    const HudFrameReading& snapshot = frame.snapshot;
    int shotTick = wanted.fileTick - offset;
    if (wanted.steamId == 0) {
        LandOnShot(snapshot, shotTick, tick);
        return;
    }
    int row = frame.historyFile.FindPlayer(wanted.steamId, 0);
    if (row < 0) {
        Log("HUD: shot asked for dropped: player %llu isn't in the demo", (unsigned long long)wanted.steamId);
        return;
    }
    LandOnShotOf(wanted.steamId, snapshot.timeScale, shotTick, tick);
    if (follow.Choose(HudPlayerKey(wanted.steamId, frame.historyFile.PlayerControllerIndex(row)))) {
        Log("HUD: follow: now player %llu: a jump to their shot", (unsigned long long)follow.Target());
    }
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
            snprintf(command, sizeof(command), "demo_pauseatservertick %d", order.demoTick + tickStepLead);
            QueueEngineCommand(command);
            break;
        case HudStepCommand::Seek:
            if (order.pausesFirst) {
                QueueEngineCommand("demo_pause");
            }
            QueueSeek(order.demoTick, tickStepSteamId);
            break;
        default:
            break;
    }
}

static void StepTick(const HudReviewFrame& frame, int tick, int direction) {
    const HudFrameReading& snapshot = frame.snapshot;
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
    int shown =
        order.command == HudStepCommand::PauseAt || order.command == HudStepCommand::Seek ? order.demoTick : tick;
    Log("HUD: tick step %s from tick %d: %s %d%s", direction > 0 ? "forward" : "back", tick, how, shown,
        hasLead ? "" : " (server tick unknown)");
}

static void UpdateTickStep(const HudFrameReading& snapshot, int tick) {
    HudStepOrder order = tickStepper.Update(tick, snapshot.isPaused, snapshot.isSkipping, NowSeconds());
    if (order.command != HudStepCommand::None) {
        RunStepOrder(order);
        Log("HUD: tick step: seek landed at tick %d, playing on to tick %d", tick, order.demoTick);
    }
}

static void UpdateLanding(const HudReviewFrame& frame, int tick) {
    const HudFrameReading& snapshot = frame.snapshot;
    double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - landingStart).count();
    int landingPauseTick = landing.Landing().pauseTick;
    switch (landing.Update(tick, frame.isSeek, snapshot.isSkipping, snapshot.isPaused, seconds)) {
        case HudLandingStep::Pause:
            QueueEngineCommand("demo_pause");
            Log("HUD: landed: paused at tick %d, %d ticks after tick %d", tick, tick - landing.AnchorTick(),
                landing.AnchorTick());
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

static void LandOnKill(const HudFrameReading& snapshot, int stopIndex, bool isVictim, int tick, int offset) {
    const ReviewJob& job = *reviewJob;
    const HudKillStop& stop = job.killStops[(size_t)stopIndex];
    HudLanding target;
    target.seekTick = stop.landing.seekTick - offset > 0 ? stop.landing.seekTick - offset : 0;
    target.pauseTick = stop.landing.pauseTick - offset;
    int killTick = stop.kill.tick - offset;
    landing.Start(target, killTick, tick);
    int player = isVictim ? stop.victim : stop.killer;
    bool isKnown = player >= 0 && player < (int)job.players.size();
    uint64_t steamId = isKnown ? job.players[(size_t)player].steamId : 0;
    int controller = isKnown ? job.players[(size_t)player].controllerIndex : 0;
    QueueSeek(target.seekTick, steamId);
    bool isFast = HudResumeAtMostRealTime(snapshot.timeScale);
    landedShotTick = -1;
    landedKill = stopIndex;
    landedKillLanding = target;
    isVictimView = isVictim;
    seenShot = {};
    landingStart = std::chrono::steady_clock::now();
    Log("HUD: landing on kill %d at tick %d (%s > %s): playing from tick %d%s in the %s's eyes, pausing at tick %d",
        stop.number, killTick, job.PlayerName(stop.killer), job.PlayerName(stop.victim), target.seekTick,
        isFast ? " at 1x" : "", isVictim ? "victim" : "killer", target.pauseTick);
    if (isKnown) {
        FollowKillPlayer(HudPlayerKey(steamId, controller));
    }
}

// The victim's latency comes from their own command, kept only around the tick on screen: read as the shot passes.
static void UpdateSeenShot(const HudReviewFrame& frame, const ReviewJob& job, int stopIndex, int tick, int offset) {
    const HudKillStop& stop = job.killStops[(size_t)stopIndex];
    if (seenShot.kill != stopIndex) {
        seenShot = {};
        seenShot.kill = stopIndex;
    }
    int shotTick = stop.shot.fileTick - offset;
    int lead = 0;
    bool isVictimKnown = stop.victim >= 0 && stop.victim < (int)job.players.size();
    if (seenShot.isKnown || !isVictimKnown || tick < shotTick || tick > shotTick + kSeenShotLookTicks ||
        !frame.shownLead(tick, &lead)) {
        return;
    }
    float latency = 0.f;
    float speed = 0.f;
    float seenFileTick = 0.f;
    int slot = job.players[(size_t)stop.victim].controllerIndex - 1;
    if (HudLatencyAt(slot, shotTick + lead, &latency)) {
        seenFileTick = HudSeenTick(stop.shot.fileTick, latency);
    }
    if (!(latency > 0.f) || !HudFileSpeedAt(frame.historyFile, stop.killer, seenFileTick, &speed)) {
        return;
    }
    seenShot.isKnown = true;
    seenShot.latencyTicks = latency;
    seenShot.speed = speed;
    Log("HUD: kill %d in the victim's eyes: %s fired at %.1f u/s on tick %d; %s's screen was %.2f ticks behind, on "
        "tick "
        "%.2f: %.1f u/s",
        stop.number, job.PlayerName(stop.killer), stop.shot.speed, shotTick, job.PlayerName(stop.victim), latency,
        seenFileTick - (float)offset, speed);
}

static void UpdateKillSteps(const HudReviewFrame& frame, HudPanelFrame& panel, int tick, bool isReady, int offset) {
    const HudFrameReading& snapshot = frame.snapshot;
    const ReviewJob* job = reviewJob.get();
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
        ReviewStepKey key{row, offset, job->killStops.size()};
        if (killSteps.key != key) {
            killSteps = {key, {}, {}};
            for (size_t i = 0; i < job->killStops.size(); i++) {
                const HudKillStop& stop = job->killStops[i];
                if (row < 0 || stop.killer == row) {
                    killSteps.stopIndexes.push_back((int)i);
                    killSteps.ticks.push_back(stop.kill.tick - offset);
                }
            }
        }
    }
    const std::vector<int>& killTicks = killSteps.ticks;
    int landedIndex = -1;
    for (size_t i = 0; i < killSteps.stopIndexes.size() && landedKill >= 0; i++) {
        if (killSteps.stopIndexes[i] == landedKill) {
            landedIndex = (int)i;
        }
    }
    if (hasKills) {
        panel.stepsState = HudStepsState::Ready;
        panel.stepCount = (int)killTicks.size();
        panel.stepPosition = HudKillPosition(killTicks, tick, landedIndex);
        panel.hasPreviousStep = HudPreviousKill(killTicks, tick, landedIndex) >= 0;
        panel.hasNextStep = HudNextKill(killTicks, tick, landedIndex) >= 0;
    }

    int step = requestedStep.exchange(0);
    if (step != 0) {
        int target = !hasKills  ? -1
                     : step > 0 ? HudNextKill(killTicks, tick, landedIndex)
                                : HudPreviousKill(killTicks, tick, landedIndex);
        if (target >= 0) {
            LandOnKill(snapshot, killSteps.stopIndexes[(size_t)target], false, tick, offset);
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
        const HudFileKill& kill = stop.kill;
        HudFormatKillLine(kill, panel.killLineLeft, sizeof(panel.killLineLeft), panel.killLineRight,
                          sizeof(panel.killLineRight));
        snprintf(panel.killerName, sizeof(panel.killerName), "%s", job->PlayerName(stop.killer));
        snprintf(panel.victimName, sizeof(panel.victimName), "%s", job->PlayerName(stop.victim));
        panel.hasKillLine = true;
        panel.isVictimView = isVictimView;
        if (isVictimView && stop.shot.fileTick >= 0) {
            UpdateSeenShot(frame, *job, landedKill, tick, offset);
            panel.hasSeenLine = true;
            panel.isSeenKnown = seenShot.isKnown;
            panel.firedSpeed = stop.shot.speed;
            panel.seenSpeed = seenShot.speed;
            panel.seenLatencyTicks = seenShot.latencyTicks;
            panel.hasKillerThreshold = stop.shot.hasThreshold;
            panel.killerThreshold = stop.shot.threshold;
        }
    }
}

void HudUpdateReview(const HudReviewFrame& frame, HudPanelFrame& panel) {
    const HudFrameReading& snapshot = frame.snapshot;
    int tick = snapshot.tick;
    bool isKillSteps = HudGetStepMode() == HudStepMode::Kills;
    panel.isKillSteps = isKillSteps;
    panel.hasKillLine = false;
    panel.isVictimView = false;
    panel.hasSeenLine = false;
    panel.isSeenKnown = false;
    panel.stepsState = frame.historyFilePath.empty() ? HudStepsState::NoFile : HudStepsState::NotReady;
    panel.stepCount = 0;
    panel.stepPosition = 0;
    panel.hasPreviousStep = false;
    panel.hasNextStep = false;

    if (frame.historyFile.IsOpen() && reviewJob == nullptr) {
        StartReview(frame.historyFilePath);
    }
    bool isIndexed = reviewJob != nullptr && reviewJob->isDone && reviewJob->isOk;
    if (reviewJob != nullptr && reviewJob->isDone && !hasLoggedReview) {
        hasLoggedReview = true;
        size_t total = 0;
        for (const std::vector<int>& ticks : reviewJob->badShotFileTicks) {
            total += ticks.size();
        }
        if (isIndexed) {
            Log("%s in %.0f ms: %zu in the file's %zu players", kHudLogBadShotsIndexed, reviewJob->milliseconds, total,
                reviewJob->badShotFileTicks.size());
            if (reviewJob->hasKills) {
                Log("%s%zu to step through", kHudLogKillsIndexed, reviewJob->killStops.size());
            } else {
                Log("HUD: kills not indexed: the history file has no kill table");
            }
        } else {
            Log("HUD: bad shots not indexed: %s", reviewJob->error.c_str());
        }
    }

    UpdateKillSheet(isIndexed, panel);

    if (!HudKeepsLandedShot(landedShotTick, tick, landing.IsActive())) {
        landedShotTick = -1;
    }

    int offset = 0;
    bool isReady = isIndexed && snapshot.isValid && frame.fileOffset(tick, &offset);
    if (isKillSteps) {
        UpdateKillSteps(frame, panel, tick, isReady, offset);
    } else {
        landedKill = -1;
        isVictimView = false;
        requestedKillView = -1;
    }
    if (isReady && !isKillSteps) {
        int row = frame.historyFile.FindPlayer(snapshot.steamId, snapshot.controllerIndex);
        ReviewStepKey key{row, offset, reviewJob->badShotFileTicks.size()};
        if (badShotSteps.key != key) {
            badShotSteps = {key, {}, {}};
            if (row >= 0 && row < (int)reviewJob->badShotFileTicks.size()) {
                for (int fileTick : reviewJob->badShotFileTicks[(size_t)row]) {
                    badShotSteps.ticks.push_back(fileTick - offset);
                }
            }
        }
        panel.stepsState = HudStepsState::Ready;
        panel.stepCount = (int)badShotSteps.ticks.size();
        panel.stepPosition = HudBadShotPosition(badShotSteps.ticks, tick, landedShotTick);
        panel.hasPreviousStep = HudPreviousBadShot(badShotSteps.ticks, tick, landedShotTick) >= 0;
        panel.hasNextStep = HudNextBadShot(badShotSteps.ticks, tick, landedShotTick) >= 0;
    }

    ReadWantedShot();
    if (wantedShot.has_value()) {
        if (isReady && !snapshot.isSkipping) {
            LandOnWantedShot(frame, tick, offset);
        } else if (std::chrono::duration<double>(std::chrono::steady_clock::now() - wantedShotSince).count() >
                   kWantedShotWaitSeconds) {
            wantedShot.reset();
            Log("HUD: shot asked for dropped: %s",
                frame.historyFilePath.empty() ? "no history file" : "the demo wasn't indexed and lined up in time");
        }
    }

    int step = isKillSteps ? 0 : requestedStep.exchange(0);
    if (step != 0) {
        int target = !isReady   ? -1
                     : step > 0 ? HudNextBadShot(badShotSteps.ticks, tick, landedShotTick)
                                : HudPreviousBadShot(badShotSteps.ticks, tick, landedShotTick);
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

void HudRequestStep(int direction) { requestedStep = direction > 0 ? 1 : -1; }

void HudRequestTickStep(int direction) { requestedTickStep = direction > 0 ? 1 : -1; }

void HudRequestShotReplay(int demoTick) { requestedReplayTick = demoTick; }

void HudRequestKillView(bool isVictim) { requestedKillView = isVictim ? 1 : 0; }

void HudRequestKillSheet() { requestedKillSheet = true; }

void HudReviewOnDemoStop() {
    landedShotTick = -1;
    landing.Stop();
    tickStepper.Reset();
    badShotSteps = {};
    landedKill = -1;
    isVictimView = false;
    seenShot = {};
    killSteps = {};
}
