#include "hud_history_store.h"

#include <cmath>
#include <map>

#include "hud_weapon.h"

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
        const HudTrackerCall& call = record.calls[i];
        switch (call.kind) {
            case HudTrackerCallKind::Gap:
                tracker->MarkGap();
                break;
            case HudTrackerCallKind::Update:
                tracker->Update(call.tick, call.speed, call.threshold, call.hasThreshold, call.isOnGround, call.shots,
                                call.shotLimit, call.isHit, call.recovery, call.hasGame ? &call.game : nullptr);
                break;
            case HudTrackerCallKind::AddShot:
                tracker->AddShot(call.tick, call.speed, call.threshold, call.verdict, call.shots, call.isTickRead,
                                 call.recovery.itemDef, call.recovery.weaponMode, call.hasGame ? &call.game : nullptr);
                break;
        }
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
    return std::sqrt(file.vx * file.vx + file.vy * file.vy);
}

void HudHeldFromFile(const HudFileRecord& file, HudRecoveryInput* recovery) {
    recovery->heldItemDef = 0;
    recovery->heldModeIndex = -1;
    if (!file.isPresent || !file.isAlive) {
        return;
    }
    const HudWeaponSpeed* weapon = file.itemDef != 0 ? FindHudWeapon(file.itemDef) : nullptr;
    recovery->heldItemDef = weapon != nullptr ? weapon->itemDefinitionIndex : file.itemDef;
    int modeIndex = 0;
    if (weapon != nullptr) {
        HudWeaponModeInput mode;
        mode.hasWeaponMode = file.weaponMode != -1;
        mode.weaponMode = file.weaponMode;
        mode.hasIsScoped = file.isScoped != -1;
        mode.isScoped = file.isScoped == 1;
        modeIndex = HudGameModeIndex(weapon, SelectHudWeaponModeIndex(*weapon, mode));
    }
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
        HudHeldFromFile(*previous, &held);
    } else {
        HudHeldFromFile(record, &held);
    }
    facts.modeIndex = held.heldModeIndex > 0 ? held.heldModeIndex : 0;
    // The gun's mode on the shot tick after the shot (an AWP unscopes as it fires), for the next shot's reference.
    HudRecoveryInput after;
    if (record.isPresent && record.isAlive && record.itemDef == shot.itemDef) {
        HudHeldFromFile(record, &after);
    }
    facts.modeIndexAfter = after.heldModeIndex;
    const HudFileRecord& at = shot.isShooterDying && previous != nullptr ? *previous : record;
    facts.isOnGround = at.isOnGround;
    facts.isCrouched = at.isCrouched;
    facts.wasOnGround = previous != nullptr ? previous->isOnGround : -1;
    facts.hasRecord = true;
    facts.record = shot.record;
    facts.hasPenaltyBefore = shot.hasPenaltyBefore;
    facts.penaltyBefore = shot.penaltyBefore;
    facts.hasPenaltyAfter = shot.hasPenaltyAfter;
    facts.penaltyAfter = shot.penaltyAfter;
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
    return HudJudgeShot(facts, tickInterval);
}

HudTickRecord HudRecordFromFile(const HudFileRecord& file, int demoTick, uint64_t player,
                                const HudShotLimit* previousLimit, const HudRecoveryInput* previousGun,
                                const HudShotGame* game) {
    HudTickRecord record;
    record.tick = demoTick;
    record.player = player;
    record.pawnIndex = file.pawnIndex;
    record.isFromFile = true;
    record.isNetworked = true;

    // The weapon's limit, as LimitOf in hud_state.cpp.
    float maxSpeed = 0.f;
    float threshold = 0.f;
    bool showsThreshold = false;
    const HudWeaponSpeed* weapon = file.itemDef != 0 ? FindHudWeapon(file.itemDef) : nullptr;
    if (weapon != nullptr) {
        HudWeaponModeInput mode;
        mode.hasWeaponMode = file.weaponMode != -1;
        mode.weaponMode = file.weaponMode;
        mode.hasIsScoped = file.isScoped != -1;
        mode.isScoped = file.isScoped == 1;
        maxSpeed = GetHudWeaponMaxSpeed(*weapon, SelectHudWeaponModeIndex(*weapon, mode));
        threshold = GetHudAccuracyThreshold(maxSpeed);
        showsThreshold = HudWeaponShowsThreshold(weapon->category);
    }
    record.limit = {showsThreshold, threshold};

    float speed = HudFileSpeed(file);
    uint64_t buttons = file.hasButtons ? file.buttons : 0;
    int8_t isOnGround = (int8_t)(file.isOnGround < 0 ? -1 : file.isOnGround > 0);
    record.hasSample = true;
    record.sample = {demoTick,   speed,   HudBarFraction(speed, maxSpeed),       showsThreshold, file.hasButtons,
                     isOnGround, buttons, HudSpeedAccuracyFor(speed, threshold), true,           file.isHit};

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
    record.gun.weaponMode = (int8_t)(file.weaponMode == 1 ? 1 : 0);
    record.gun.isCrouched = (int8_t)file.isCrouched;
    HudHeldFromFile(file, &record.gun);
    // As the live frame's (HudSnapshot::shotRecovery): the tick before's gun, this tick's stance and held weapon.
    update.recovery = previousGun != nullptr && previousGun->itemDef != 0 ? *previousGun : record.gun;
    update.recovery.isCrouched = record.gun.isCrouched;
    update.recovery.heldItemDef = record.gun.heldItemDef;
    update.recovery.heldModeIndex = record.gun.heldModeIndex;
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
        // A bot's key is its controller index (PlayerKey in hud_state.cpp).
        bool isBot = (key >> 32) == 0xB07;
        int row = isBot ? file.FindPlayer(0, (int)(key & 0xFFFFFFFF)) : file.FindPlayer(key, 0);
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
    if (request.file != nullptr) {
        int row = request.file->FindPlayer(request.steamId, request.controllerIndex);
        if (row < 0 || !request.file->Read(row, oldest + request.fileOffset, request.tick - 1 + request.fileOffset,
                                           &fileRecords)) {
            fileRecords.clear();
        }
    }

    // Newest first, then turned around.
    std::vector<HudTickRecord> picked;
    picked.reserve((size_t)(request.tick - oldest));
    int filePawn = -1;
    int fileRow = request.file != nullptr ? request.file->FindPlayer(request.steamId, request.controllerIndex) : -1;
    float fileInterval =
        request.file != nullptr && request.file->TickInterval() > 0.f ? request.file->TickInterval() : 1.f / 64.f;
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
                HudShotGame game;
                if (shot != nullptr) {
                    const HudFileRecord* before = tick > oldest ? &fileRecords[(size_t)(tick - 1 - oldest)] : nullptr;
                    game = HudJudgeFileShot(*shot, file, before, fileInterval);
                }
                picked.push_back(
                    HudRecordFromFile(file, tick, request.player, nullptr, nullptr, shot != nullptr ? &game : nullptr));
                result.fileTicks++;
                continue;
            }
        }
        const HudTickRecord* live =
            request.retention != nullptr ? request.retention->Find(tick, request.player) : nullptr;
        if (live == nullptr || live->pawnIndex != request.pawnIndex) {
            break;  // nothing known, or another pawn: watching, the graph started over there
        }
        picked.push_back(*live);
        result.liveTicks++;
    }

    for (size_t i = picked.size(); i-- > 0;) {
        HudTickRecord& record = picked[i];
        // The file's shots are judged by the limit of the tick before, and put in bursts by its gun, as live ones
        // (HudShotLimit, HudRecoveryInput).
        if (record.isFromFile && i + 1 < picked.size() && picked[i + 1].tick == record.tick - 1) {
            record.calls[0].shotLimit = picked[i + 1].limit;
            if (picked[i + 1].gun.itemDef != 0) {
                // The tick before's gun, this tick's stance and held weapon.
                HudRecoveryInput own = record.calls[0].recovery;
                record.calls[0].recovery = picked[i + 1].gun;
                record.calls[0].recovery.isCrouched = own.isCrouched;
                record.calls[0].recovery.heldItemDef = own.heldItemDef;
                record.calls[0].recovery.heldModeIndex = own.heldModeIndex;
            }
        }
        HudReplayRecord(record, history, tracker);
    }

    if (!picked.empty()) {
        result.firstTick = picked.back().tick;
        if (picked.front().tick == request.tick - 1) {
            result.hasLast = true;
            result.last = picked.front();
        }
    }
    result.shots = tracker->MarkerCount();
    return result;
}
