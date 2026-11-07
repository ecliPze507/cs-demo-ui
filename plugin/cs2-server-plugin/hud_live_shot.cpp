#include "hud_live_shot.h"

#include <vector>

#include "hud_history_store.h"

const char* HudFactsSourceName(HudFactsSource source) {
    switch (source) {
        case HudFactsSource::Extra:
            return "extra";
        case HudFactsSource::File:
            return "file";
        default:
            return "live";
    }
}

// The file's entry for a shot on fileTick, by this gun: on its tick, else the tick before or after (the record's tick
// and the HUD's shot tick are a tick apart for a time exactly on a tick).
static const HudFileShot* FileEntryOf(const HudHistoryFile& file, int row, int fileTick, const HudWeaponSpeed* weapon) {
    for (int delta : {0, -1, 1}) {
        int count = 0;
        const HudFileShot* first = file.ShotAt(row, fileTick + delta, &count);
        for (int i = 0; first != nullptr && i < count; i++) {
            const HudFileShot* entry = first + i;
            if (weapon == nullptr || entry->itemDef == weapon->itemDefinitionIndex) {
                return entry;
            }
        }
    }
    return nullptr;
}

HudLiveJudgement HudJudgeLiveShot(const HudLiveShot& shot, float tickInterval) {
    HudLiveJudgement judgement;
    HudFactsSource* source = &judgement.source;
    float* speed = &judgement.speed;
    // (a) The history file's entry.
    if (shot.file != nullptr && shot.file->HasShotTable() && shot.fileRow >= 0 && shot.shotTick >= 0) {
        const HudFileShot* entry = FileEntryOf(*shot.file, shot.fileRow, shot.shotTick + shot.fileOffset, shot.weapon);
        std::vector<HudFileRecord> records;
        if (entry != nullptr && shot.file->Read(shot.fileRow, entry->tick - 1, entry->tick, &records) &&
            records.size() == 2) {
            *source = HudFactsSource::File;
            const HudFileRecord& at = entry->isShooterDying ? records[0] : records[1];
            if (at.isPresent && at.isAlive && at.hasVelocity) {
                *speed = HudFileSpeed(at);
            }
            judgement.isOnGround = at.isPresent ? at.isOnGround : -1;
            judgement.game = HudJudgeFileShot(*entry, records[1], &records[0], tickInterval);
            return judgement;
        }
    }
    HudShotFacts facts;
    static const HudGameTicks kNone;
    const HudGameTicks& ticks = shot.ticks != nullptr ? *shot.ticks : kNone;
    int shotTick = shot.shotTick;
    if (shot.isRecordOnly && shot.record != nullptr) {
        shotTick = HudRecordOnlyFacts(ticks, *shot.record, shot.weapon, shot.isShooterDying, &facts, speed);
    } else {
        facts.weapon = shot.weapon;
        if (shotTick >= 0) {
            HudFactsFromTicks(ticks, shotTick, shot.weapon, &facts);
            const HudGameTick* state = ticks.At(shotTick);
            *speed = state != nullptr && state->hasSpeed ? state->speed : -1.f;
        }
        if (shot.record != nullptr) {
            facts.hasRecord = true;
            facts.record = shot.record->values;
        }
    }
    // (b) Extra's attack time for the punch. The base ticks' unit comes from the shot tick's own recoil base: without
    // it (the shooter died on the shot's tick) the punch is unknown.
    if (shot.record != nullptr && shot.record->values.hasExtra && shot.record->attackTick > 0) {
        double attack = shot.record->attackTick + (double)shot.record->attackFrac;
        const HudGameTick* after = shot.isShooterDying ? nullptr : ticks.At(shotTick);
        HudPunchStatesAt(ticks.At(shotTick - 1), after, attack, HudPunchBaseUnit(after), &facts);
        *source = HudFactsSource::Extra;
    }
    judgement.isOnGround = facts.isOnGround;
    judgement.game = HudJudgeShot(facts, tickInterval);
    return judgement;
}
