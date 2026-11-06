#include "hud_tally.h"

#include <algorithm>
#include <climits>

#include "hud_ticks.h"

void HudSteadyLead::Update(bool isSkipping, float timeScale, int tick, bool hasLead, int lead) {
    if (isSkipping || timeScale != timeScale_ || count_ == 0) {
        Clear();
        timeScale_ = isSkipping ? 0.f : timeScale;
        tick_ = -1;
    }
    if (!isSkipping && hasLead && tick != tick_) {
        Add(lead);
        tick_ = tick;
    }
}

void HudSteadyLead::Add(int lead) {
    Entry* entry = nullptr;
    Entry* kept = nullptr;
    for (int i = 0; i < count_; i++) {
        entry = entries_[i].lead == lead ? &entries_[i] : entry;
        kept = entries_[i].lead == value_ ? &entries_[i] : kept;
    }
    if (entry == nullptr && count_ < kHudLeadValues) {
        entry = &entries_[count_++];
        *entry = {lead, 0};
    } else if (entry == nullptr) {
        // Full (a lead seen once each, far apart): the rarest other than the one kept makes room.
        for (int i = 0; i < count_; i++) {
            if (&entries_[i] != kept && (entry == nullptr || entries_[i].frames < entry->frames)) {
                entry = &entries_[i];
            }
        }
        *entry = {lead, 0};
    }
    entry->frames++;
    if (kept == nullptr || entry->frames > kept->frames) {
        value_ = lead;
    }
}

HudTallyRecord HudFirstShotTally::Record(uint64_t player, int tick, int round, HudShotVerdict verdict, bool isWatched,
                                         HudBurstStart start, int windowTicks) {
    std::vector<Shot>& shots = shots_[player];
    auto it = std::lower_bound(shots.begin(), shots.end(), tick - kHudSameShotTicks,
                               [](const Shot& shot, int value) { return shot.tick < value; });
    if (it != shots.end() && it->tick <= tick + kHudSameShotTicks) {
        // Seen again (a seek back): a known start takes the place of an unknown one, the first reading having begun
        // too close before it.
        if (it->start == HudBurstStart::Unknown && start != HudBurstStart::Unknown) {
            it->start = start;
            it->windowTicks = windowTicks;
        }
        if (!isWatched || it->isWatched) {
            return HudTallyRecord::Duplicate;
        }
        HudBurstStart kept = start != HudBurstStart::Unknown ? start : it->start;
        *it = {tick, round, verdict, true, kept, windowTicks};
        // The tick moved by up to kHudSameShotTicks: keep the order if a neighbour was that close.
        std::sort(shots.begin(), shots.end(), [](const Shot& a, const Shot& b) { return a.tick < b.tick; });
        return HudTallyRecord::Replaced;
    }
    shots.insert(it, {tick, round, verdict, isWatched, start, windowTicks});
    return HudTallyRecord::Added;
}

void HudFirstShotTally::AddWatched(int from, int to) {
    // Usually the newest stretch grows by a tick or two.
    if (!watched_.empty() && from >= watched_.back().first && from <= watched_.back().second + 1) {
        watched_.back().second = std::max(watched_.back().second, to);
        return;
    }

    auto it = std::upper_bound(watched_.begin(), watched_.end(), std::make_pair(from, INT_MAX));
    if (it != watched_.begin() && std::prev(it)->second + 1 >= from) {
        --it;
        it->second = std::max(it->second, to);
    } else {
        it = watched_.insert(it, {from, to});
    }
    auto next = std::next(it);
    while (next != watched_.end() && next->first <= it->second + 1) {
        it->second = std::max(it->second, next->second);
        next = watched_.erase(next);
        it = std::prev(next);
    }
}

void HudFirstShotTally::Watch(int tick, int round, bool isFreezePeriod) {
    auto noteStart = [&]() {
        auto start = roundStart_.find(round);
        if (start == roundStart_.end() || tick < start->second) {
            roundStart_[round] = tick;
        }
    };
    if (hasLast_ && tick >= lastTick_ && tick - lastTick_ <= kHudMaxTickJump) {
        AddWatched(lastTick_, tick);
        // Both known: the counter turning readable mid-round isn't a round start.
        if (round != lastRound_ && round >= 0 && lastRound_ >= 0) {
            noteStart();
        }
    } else {
        AddWatched(tick, tick);
    }
    if (isFreezePeriod && round >= 0) {
        // Any tick of the freeze time will do as the start, so one the watching since then reaches. A seek at fast
        // playback shows a few ticks, steps back and seeks again: the earlier ticks were a stretch of their own, and
        // the round read "partial" to its end (MM_1 at 4x, 4 Nov 2026).
        auto start = roundStart_.find(round);
        if (start == roundStart_.end() || tick < start->second || !IsWatched(start->second, tick)) {
            roundStart_[round] = tick;
        }
    }
    hasLast_ = true;
    lastTick_ = tick;
    lastRound_ = round;
}

bool HudFirstShotTally::IsWatched(int from, int to) const {
    auto it = std::upper_bound(watched_.begin(), watched_.end(), std::make_pair(from, INT_MAX));
    if (it == watched_.begin()) {
        return false;
    }
    --it;
    return it->first <= from && it->second >= to;
}

HudFirstShotCounts HudFirstShotTally::Count(uint64_t player, int tick, int round, bool isWarmup) const {
    HudFirstShotCounts counts;
    counts.hasRound = round >= 0;
    counts.isWarmup = isWarmup;
    auto start = roundStart_.find(round);
    counts.isPartialRound = !counts.hasRound || start == roundStart_.end() || !IsWatched(start->second, tick);

    auto found = shots_.find(player);
    if (found == shots_.end()) {
        return counts;
    }

    int recentTotal = 0;
    const Shot* previous = nullptr;
    for (const Shot& shot : found->second) {
        if (shot.tick > tick) {
            break;
        }
        bool isNewBurst;
        if (previous == nullptr || shot.round != previous->round) {
            isNewBurst = true;
        } else if (shot.start != HudBurstStart::Unknown) {
            isNewBurst = shot.start == HudBurstStart::Starts;
        } else {
            isNewBurst = shot.tick - previous->tick > shot.windowTicks;
        }
        previous = &shot;
        // A first shot counts only when the stretch before it, as long as the gun can take to recover, was watched:
        // else an earlier shot of the same burst may have gone unseen.
        if (!isNewBurst || !IsWatched(shot.tick - shot.windowTicks, shot.tick)) {
            continue;
        }

        counts.recent[recentTotal % kHudBurstHistory] = shot.verdict;
        recentTotal++;
        // Neither accurate nor not: left out of the counts, still in the strip.
        if (shot.verdict == HudShotVerdict::Unknown || shot.verdict == HudShotVerdict::Borderline) {
            continue;
        }
        bool isAccurate = shot.verdict == HudShotVerdict::Accurate;
        counts.demoTotal++;
        counts.demoAccurate += isAccurate ? 1 : 0;
        if (counts.hasRound && shot.round == round) {
            counts.roundTotal++;
            counts.roundAccurate += isAccurate ? 1 : 0;
        }
    }

    counts.recentCount = recentTotal < kHudBurstHistory ? recentTotal : kHudBurstHistory;
    if (recentTotal > kHudBurstHistory) {
        HudShotVerdict ordered[kHudBurstHistory];
        for (int i = 0; i < kHudBurstHistory; i++) {
            ordered[i] = counts.recent[(recentTotal + i) % kHudBurstHistory];
        }
        std::copy(ordered, ordered + kHudBurstHistory, counts.recent);
    }
    return counts;
}

void HudFirstShotTally::Clear() {
    shots_.clear();
    watched_.clear();
    roundStart_.clear();
    hasLast_ = false;
    lastRound_ = -1;
}
