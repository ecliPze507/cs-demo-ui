#include "hud_history_store.h"

#include <cmath>
#include <map>

#include "hud_game_shot.h"
#include "hud_player_key.h"
#include "hud_ticks.h"
#include "hud_velocity.h"
#include "hud_weapon.h"

int HudFindFilePlayer(const HudHistoryFile& file, uint64_t key) {
    return file.FindPlayer(HudKeySteamId(key), HudKeyControllerIndex(key));
}

void HudRecordCall(HudTickRecord* record, const HudTrackerCall& call) {
    if (call.kind == HudTrackerCallKind::AddShot && call.shots <= 0) {
        return;
    }
    if (call.kind == HudTrackerCallKind::Update && call.shots <= 0) {
        for (int i = 0; i < record->callCount; i++) {
            if (record->calls[i].kind == HudTrackerCallKind::Update && record->calls[i].tick == call.tick) {
                return;
            }
        }
    }
    if (call.kind == HudTrackerCallKind::Gap && record->callCount > 0 &&
        record->calls[record->callCount - 1].kind == HudTrackerCallKind::Gap) {
        return;
    }
    if (record->callCount == kHudTickCalls) {
        record->isCallsCut = true;
        return;
    }
    record->calls[record->callCount++] = call;
}

void HudReplayRecord(const HudTickRecord& record, HudSpeedHistory* history, HudShotTracker* tracker) {
    if (record.hasSample) {
        history->Put(record.sample);
    }
    for (int i = 0; i < record.callCount; i++) {
        tracker->Apply(record.calls[i]);
    }
}

HudRetention::HudRetention() : slots_((size_t)kHudRetainedTicks) {}

HudTickRecord& HudRetention::Live(int tick, uint64_t player, int pawnIndex, uint32_t pass) {
    HudTickRecord& slot = slots_[(size_t)(tick % kHudRetainedTicks)];
    if (slot.tick != tick || slot.player != player || slot.pawnIndex != pawnIndex || slot.pass != pass) {
        slot = HudTickRecord();
        slot.tick = tick;
        slot.player = player;
        slot.pawnIndex = pawnIndex;
        slot.pass = pass;
    }
    return slot;
}

const HudTickRecord* HudRetention::Find(int tick, uint64_t player) const {
    if (tick < 0) {
        return nullptr;
    }
    const HudTickRecord& slot = slots_[(size_t)(tick % kHudRetainedTicks)];
    return slot.tick == tick && slot.player == player && slot.hasSample ? &slot : nullptr;
}

void HudRetention::Clear() {
    for (HudTickRecord& slot : slots_) {
        slot = HudTickRecord();
    }
}

float HudFileSpeed(const HudFileRecord& file) {
    if (!file.isAlive) {
        return 0.f;  // as the speed tracker reports a dead pawn
    }
    return HudHorizontalSpeed(file.vx, file.vy);
}

// The weapon held on a tick of the file and its mode index, for Rule F's events (HudRecoveryInput). Unknown (-1)
// when dead or holding nothing, as live: the file's item 0 is also a def the demo didn't give.
static void HeldFromFile(const HudFileRecord& file, HudRecoveryInput* recovery) {
    recovery->heldItemDef = 0;
    recovery->heldModeIndex = -1;
    if (!file.isPresent || !file.isAlive || file.itemDef == 0) {
        return;
    }
    const HudWeaponSpeed* weapon = FindHudWeapon(file.itemDef);
    recovery->heldItemDef = weapon != nullptr ? weapon->itemDefinitionIndex : file.itemDef;
    int modeIndex = weapon != nullptr
                        ? HudGameModeIndex(weapon, HudWeaponLimitOf(weapon, file.weaponMode, file.isScoped).modeIndex)
                        : 0;
    recovery->heldModeIndex = (int8_t)modeIndex;
}

HudShotGame HudJudgeFileShot(const HudFileShot& shot, const HudFileRecord& record, const HudFileRecord* before,
                             float tickInterval) {
    HudShotFacts facts;
    facts.weapon = FindHudWeapon(shot.itemDef);
    const HudFileRecord* previous = before != nullptr && before->isPresent && before->isAlive ? before : nullptr;
    // The mode index of the tick before, when it held the gun (a switch on it has another's); else the shot tick's.
    HudRecoveryInput held;
    if (previous != nullptr && previous->itemDef == shot.itemDef) {
        HeldFromFile(*previous, &held);
    } else {
        HeldFromFile(record, &held);
    }
    facts.modeIndex = held.heldModeIndex > 0 ? held.heldModeIndex : 0;
    const HudFileRecord& at = shot.isShooterDying && previous != nullptr ? *previous : record;
    facts.isOnGround = at.isOnGround;
    facts.isCrouched = at.isCrouched;
    facts.wasOnGround = previous != nullptr ? previous->isOnGround : -1;
    facts.hasRecord = true;
    facts.record = shot.record;
    facts.hasPenaltyBefore = shot.hasPenaltyBefore;
    facts.penaltyBefore = shot.penaltyBefore;
    facts.hasRecoilIndexBefore = shot.hasRecoilIndexBefore;
    facts.recoilIndexBefore = shot.recoilIndexBefore;
    // The tick before's hit punch, and the shot tick's when it differs (a hit in the shot's own tick).
    facts.punchStates = 0;
    if (shot.hasPunchBefore) {
        facts.punch[facts.punchStates++] = shot.punchBefore;
    }
    bool isSame = shot.hasPunchBefore && shot.punchAfter.ticksSinceBase == shot.punchBefore.ticksSinceBase &&
                  shot.punchAfter.angle[0] == shot.punchBefore.angle[0] &&
                  shot.punchAfter.angle[1] == shot.punchBefore.angle[1] &&
                  shot.punchAfter.angle[2] == shot.punchBefore.angle[2];
    if (shot.hasPunchAfter && !isSame) {
        facts.punch[facts.punchStates++] = shot.punchAfter;
    }
    HudShotGame game = HudJudgeShot(facts, tickInterval);
    game.hitsEnemy = shot.hitsEnemy;
    return game;
}

int HudFileHitPunchMs(const HudHistoryFile& file, int row, int fileTick, bool isHit) {
    if (!isHit || !file.HasKickTable()) {
        return -1;
    }
    for (int before : kHudHitPunchBefore) {
        if (const HudFileKick* kick = HudFindKick(file.Kicks(), row, fileTick - before, fileTick - before)) {
            return HudHitPunchMs(kick->angle);
        }
    }
    return 0;
}

HudTickRecord HudRecordFromFile(const HudFileRecord& file, int demoTick, uint64_t player,
                                const HudShotLimit* previousLimit, const HudRecoveryInput* previousGun,
                                const HudShotGame* game, int hitPunchMs) {
    HudTickRecord record;
    record.tick = demoTick;
    record.player = player;
    record.pawnIndex = file.pawnIndex;
    record.isFromFile = true;
    record.isNetworked = true;

    const HudWeaponSpeed* weapon = file.itemDef != 0 ? FindHudWeapon(file.itemDef) : nullptr;
    HudWeaponLimit limit = HudWeaponLimitOf(weapon, file.weaponMode, file.isScoped);
    float maxSpeed = limit.maxSpeed;
    float threshold = limit.threshold;
    bool showsThreshold = limit.showsThreshold;
    record.limit = {showsThreshold, threshold};

    float speed = HudFileSpeed(file);
    uint64_t buttons = file.hasButtons ? file.buttons : 0;
    int8_t isOnGround = (int8_t)(file.isOnGround < 0 ? -1 : file.isOnGround > 0);
    record.hasSample = true;
    record.sample = {demoTick,   speed,   HudBarFraction(speed, maxSpeed),       showsThreshold, file.hasButtons,
                     isOnGround, buttons, HudSpeedAccuracyFor(speed, threshold), true,           file.isHit};
    record.sample.hitPunchMs = (int16_t)(file.isHit ? hitPunchMs : -1);

    HudTrackerCall update;
    update.kind = HudTrackerCallKind::Update;
    update.tick = demoTick;
    update.speed = speed;
    update.threshold = threshold;
    update.hasThreshold = showsThreshold;
    update.isOnGround = isOnGround;
    update.shots = file.shots;
    update.isHit = file.isHit;
    update.shotLimit = previousLimit != nullptr ? *previousLimit : record.limit;
    record.gun.itemDef = weapon != nullptr ? weapon->itemDefinitionIndex : 0;
    record.gun.weaponMode = (int8_t)HudFireMode(file.weaponMode);
    record.gun.isCrouched = (int8_t)file.isCrouched;
    HeldFromFile(file, &record.gun);
    update.recovery = HudShotRecovery(previousGun, record.gun);
    if (game != nullptr && file.shots > 0) {
        update.hasGame = true;
        update.game = *game;
    }
    record.calls[0] = update;
    record.callCount = 1;
    return record;
}

namespace {

struct Candidate {
    int shownTick;
    float speed;
};

// The most common value, ties to the smallest; false when there are none.
bool MostCommon(const std::vector<int>& values, int* result) {
    std::map<int, int> counts;
    for (int value : values) {
        counts[value]++;
    }
    int best = 0;
    for (const auto& entry : counts) {
        if (entry.second > best) {
            best = entry.second;
            *result = entry.first;
        }
    }
    return best > 0;
}

}  // namespace

bool HudShownLead(const HudRetention& retention, float timeScale, int* lead) {
    std::map<int, int> counts;
    int total = 0;
    for (int i = 0; i < retention.Capacity(); i++) {
        const HudTickRecord& record = retention.Slot(i);
        if (record.tick >= 0 && !record.isFromFile && record.hasSample && record.sample.isDrawn &&
            record.shownTick >= 0 && record.timeScale == timeScale) {
            counts[record.shownTick - record.tick]++;
            total++;
        }
    }
    if (total < kHudLeadMinTicks) {
        return false;
    }
    // The state shown only ever lags its steady lead: on a few frames at 1x, on a third at 4x, and by up to 18 ticks
    // for a second after a seek there (4 Nov 2026). The most common value can be a lagging one; the largest seen a few
    // times is the lead.
    for (auto it = counts.rbegin(); it != counts.rend(); ++it) {
        if (it->second >= kHudLeadMinSeen) {
            *lead = it->first;
            return true;
        }
    }
    return false;
}

HudAlignment HudAlignHistoryFile(const HudRetention& retention, const HudHistoryFile& file) {
    // The kept live ticks, by player, and how far the shown tick ran ahead of the demo's.
    std::map<uint64_t, std::vector<Candidate>> byPlayer;
    std::vector<int> leads;
    for (int i = 0; i < retention.Capacity(); i++) {
        const HudTickRecord& record = retention.Slot(i);
        if (record.tick < 0 || record.isFromFile || !record.hasSample || !record.sample.isDrawn ||
            !record.isNetworked || record.timeScale <= 0.f || record.shownTick < 0 ||
            record.sample.speed < kHudAlignMinSpeed) {
            continue;
        }
        byPlayer[record.player].push_back({record.shownTick, record.sample.speed});
        leads.push_back(record.shownTick - record.tick);
    }
    HudAlignment alignment;
    int lead = 0;
    if (!MostCommon(leads, &lead)) {
        return alignment;
    }

    // Offsets around the file being on the demo's ticks: file tick = shown tick - lead + k.
    int compared = 0;
    int matched[2 * kHudAlignMaxOffset + 1] = {};
    int exact[2 * kHudAlignMaxOffset + 1] = {};
    std::vector<HudFileRecord> records;
    for (const auto& entry : byPlayer) {
        uint64_t key = entry.first;
        int row = HudFindFilePlayer(file, key);
        if (row < 0) {
            continue;
        }
        int first = entry.second.front().shownTick;
        int last = first;
        for (const Candidate& candidate : entry.second) {
            first = candidate.shownTick < first ? candidate.shownTick : first;
            last = candidate.shownTick > last ? candidate.shownTick : last;
        }
        int from = first - lead - kHudAlignMaxOffset;
        if (!file.Read(row, from, last - lead + kHudAlignMaxOffset, &records)) {
            continue;
        }
        for (const Candidate& candidate : entry.second) {
            compared++;
            for (int k = -kHudAlignMaxOffset; k <= kHudAlignMaxOffset; k++) {
                const HudFileRecord& f = records[(size_t)(candidate.shownTick - lead + k - from)];
                if (!f.isPresent || !f.hasVelocity) {
                    continue;
                }
                float speed = HudFileSpeed(f);
                int i = k + kHudAlignMaxOffset;
                matched[i] += std::fabs(speed - candidate.speed) <= kHudAlignTolerance ? 1 : 0;
                exact[i] += speed == candidate.speed ? 1 : 0;
            }
        }
    }

    int best = 0;
    for (int i = 1; i < 2 * kHudAlignMaxOffset + 1; i++) {
        best = matched[i] > matched[best] ? i : best;
    }
    for (int i = 0; i < 2 * kHudAlignMaxOffset + 1; i++) {
        if (i != best && matched[i] > alignment.secondBest) {
            alignment.secondBest = matched[i];
        }
    }
    alignment.compared = compared;
    alignment.matched = matched[best];
    alignment.exact = exact[best];
    alignment.shownOffset = best - kHudAlignMaxOffset - lead;
    alignment.isLinedUp = compared >= kHudAlignMinTicks && alignment.matched >= kHudAlignMinShare * (float)compared &&
                          alignment.secondBest * 2 < alignment.matched;
    return alignment;
}
HudRestoreResult HudRestoreGraph(const HudRestoreRequest& request, HudSpeedHistory* history, HudShotTracker* tracker) {
    HudRestoreResult result;
    history->Clear();
    tracker->Clear();
    int oldest = request.tick - request.ticks;
    if (oldest < 0) {
        oldest = 0;
    }
    if (request.tick - 1 < oldest) {
        return result;
    }

    std::vector<HudFileRecord> fileRecords;
    int fileRow = request.file != nullptr ? HudFindFilePlayer(*request.file, request.player) : -1;
    if (fileRow < 0 || !request.file->Read(fileRow, oldest + request.fileOffset, request.tick - 1 + request.fileOffset,
                                           &fileRecords)) {
        fileRecords.clear();
    }

    // Picked newest first; the file's ticks are made into records oldest first, each with the tick before.
    struct Picked {
        int tick = 0;
        const HudFileRecord* file = nullptr;  // else record is the live one
        int hitPunchMs = -1;
        bool hasGame = false;
        HudShotGame game;
        HudTickRecord record;
    };
    std::vector<Picked> picked;
    picked.reserve((size_t)(request.tick - oldest));
    int filePawn = -1;
    float fileInterval = HudTickIntervalOrDefault(request.file != nullptr ? request.file->TickInterval() : 0.f);
    for (int tick = request.tick - 1; tick >= oldest; tick--) {
        if (!fileRecords.empty()) {
            const HudFileRecord& file = fileRecords[(size_t)(tick - oldest)];
            if (file.isPresent && file.hasVelocity) {
                // The file's pawn numbering is the parser's: a change of pawn within it, or a death, ends the
                // stretch, as it would have live.
                if (!file.isAlive || (filePawn != -1 && file.pawnIndex != filePawn)) {
                    break;
                }
                filePawn = file.pawnIndex;
                // The tick's shots as the game recorded them (version 5), judged as a live frame judges them.
                const HudFileShot* shot =
                    file.shots > 0 ? request.file->ShotAt(fileRow, tick + request.fileOffset) : nullptr;
                Picked fromFile;
                fromFile.tick = tick;
                fromFile.file = &file;
                fromFile.hitPunchMs = HudFileHitPunchMs(*request.file, fileRow, tick + request.fileOffset, file.isHit);
                if (shot != nullptr) {
                    const HudFileRecord* before = tick > oldest ? &fileRecords[(size_t)(tick - 1 - oldest)] : nullptr;
                    fromFile.hasGame = true;
                    fromFile.game = HudJudgeFileShot(*shot, file, before, fileInterval);
                }
                picked.push_back(fromFile);
                result.fileTicks++;
                continue;
            }
        }
        const HudTickRecord* live =
            request.retention != nullptr ? request.retention->Find(tick, request.player) : nullptr;
        if (live == nullptr || live->pawnIndex != request.pawnIndex) {
            break;  // nothing known, or another pawn: watching, the graph started over there
        }
        Picked fromLive;
        fromLive.tick = tick;
        fromLive.record = *live;
        picked.push_back(fromLive);
        result.liveTicks++;
    }

    for (size_t i = picked.size(); i-- > 0;) {
        Picked& p = picked[i];
        if (p.file != nullptr) {
            // The file's shots are judged by the limit of the tick before, and put in bursts by its gun, as live ones
            // (HudShotLimit, HudRecoveryInput).
            const HudTickRecord* before =
                i + 1 < picked.size() && picked[i + 1].tick == p.tick - 1 ? &picked[i + 1].record : nullptr;
            p.record = HudRecordFromFile(*p.file, p.tick, request.player, before != nullptr ? &before->limit : nullptr,
                                         before != nullptr ? &before->gun : nullptr, p.hasGame ? &p.game : nullptr,
                                         p.hitPunchMs);
        }
        HudReplayRecord(p.record, history, tracker);
    }

    if (!picked.empty()) {
        result.firstTick = picked.back().tick;
        if (picked.front().tick == request.tick - 1) {
            result.hasLast = true;
            result.last = picked.front().record;
        }
    }
    result.shots = tracker->MarkerCount();
    return result;
}

void HudFileFollower::Clear() {
    history_.Clear();
    tracker_.Clear();
    player_ = 0;
    fileOffset_ = 0;
    tick_ = -1;
    filePawn_ = -1;
    isStopped_ = false;
    gapTicks_ = 0;
    state_ = HudFileRecord();
    record_ = HudTickRecord();
}

bool HudFileFollower::Follow(const HudHistoryFile& file, int fileOffset, uint64_t player, int tick) {
    int row = HudFindFilePlayer(file, player);
    if (row < 0 || tick < 0) {
        Clear();
        return false;
    }
    float interval = HudTickIntervalOrDefault(file.TickInterval());
    bool isNext = tick_ >= 0 && player == player_ && fileOffset == fileOffset_ && tick >= tick_ &&
                  tick - tick_ <= kHudFollowMaxStep;
    if (!isNext) {
        Clear();
        tracker_.SetTickInterval(interval);
        HudRestoreRequest request;
        request.tick = tick + 1;
        request.player = player;
        request.file = &file;
        request.fileOffset = fileOffset;
        HudRestoreResult result = HudRestoreGraph(request, &history_, &tracker_);
        if (!result.hasLast || !file.Read(row, tick + fileOffset, tick + fileOffset, &read_) || read_.empty()) {
            Clear();
            return false;
        }
        player_ = player;
        fileOffset_ = fileOffset;
        tick_ = tick;
        state_ = read_[0];
        record_ = result.last;
        filePawn_ = state_.pawnIndex;
        return true;
    }
    if (tick == tick_ || isStopped_) {
        return true;
    }

    int from = tick_;
    if (!file.Read(row, from + fileOffset, tick + fileOffset, &read_)) {
        Clear();
        return false;
    }
    for (int t = from + 1; t <= tick; t++) {
        const HudFileRecord& read = read_[(size_t)(t - from)];
        bool isGap = !read.isPresent || !read.hasVelocity;
        if (isGap ? ++gapTicks_ > kHudFollowMaxGap : !read.isAlive || read.pawnIndex != filePawn_) {
            isStopped_ = true;
            break;
        }
        HudFileRecord carried;
        if (isGap) {
            // No update of the player on this tick: the tick before's state, as the game shows it, without its shots.
            carried = state_;
            carried.shots = 0;
            carried.isHit = false;
        } else {
            gapTicks_ = 0;
        }
        const HudFileRecord& state = isGap ? carried : read;
        // The tick's shots as the game recorded them, judged as HudRestoreGraph judges them.
        const HudFileShot* shot = !isGap && state.shots > 0 ? file.ShotAt(row, t + fileOffset) : nullptr;
        HudShotGame game;
        if (shot != nullptr) {
            game = HudJudgeFileShot(*shot, state, &read_[(size_t)(t - from - 1)], interval);
        }
        int hitPunchMs = HudFileHitPunchMs(file, row, t + fileOffset, state.isHit);
        HudTickRecord record = HudRecordFromFile(state, t, player, &record_.limit, &record_.gun,
                                                 shot != nullptr ? &game : nullptr, hitPunchMs);
        HudReplayRecord(record, &history_, &tracker_);
        record_ = record;
        state_ = state;
        tick_ = t;
    }
    return true;
}
