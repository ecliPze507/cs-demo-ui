#include "hud_fire_bullets.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "hud_history_store.h"

namespace {

// Protobuf's wire types.
constexpr uint32_t kVarint = 0;
constexpr uint32_t kFixed64 = 1;
constexpr uint32_t kLengthDelimited = 2;
constexpr uint32_t kFixed32 = 5;

// Field numbers, cs_gameevents.proto.
constexpr uint32_t kFieldMode = 4;
constexpr uint32_t kFieldPlayer = 6;
constexpr uint32_t kFieldInaccuracy = 7;
constexpr uint32_t kFieldRecoilIndex = 8;
constexpr uint32_t kFieldSpread = 9;
constexpr uint32_t kFieldItemDef = 11;
constexpr uint32_t kFieldExtra = 16;
constexpr uint32_t kFieldTick = 19;
// CMsgTEFireBullets.Extra.
constexpr uint32_t kExtraAimPunch = 1;
constexpr uint32_t kExtraAttackTick = 2;
constexpr uint32_t kExtraAttackFrac = 3;
constexpr uint32_t kExtraInaccuracyMove = 6;
constexpr uint32_t kExtraInaccuracyAir = 7;
// CMsgQAngle.
constexpr uint32_t kAngleX = 1;
constexpr uint32_t kAngleY = 2;
constexpr uint32_t kAngleZ = 3;

struct Reader {
    const uint8_t* at;
    const uint8_t* end;

    bool Varint(uint64_t* value) {
        uint64_t result = 0;
        for (int shift = 0; shift < 64 && at < end; shift += 7) {
            uint8_t byte = *at++;
            result |= (uint64_t)(byte & 0x7F) << shift;
            if ((byte & 0x80) == 0) {
                *value = result;
                return true;
            }
        }
        return false;
    }

    bool Fixed32(uint32_t* value) {
        if (end - at < 4) {
            return false;
        }
        *value = (uint32_t)at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 | (uint32_t)at[3] << 24;
        at += 4;
        return true;
    }

    bool Float(float* value) {
        uint32_t bits = 0;
        if (!Fixed32(&bits)) {
            return false;
        }
        memcpy(value, &bits, sizeof(*value));
        return true;
    }

    // A field's key: its number and wire type.
    bool Key(uint32_t* field, uint32_t* wireType) {
        uint64_t key = 0;
        if (!Varint(&key) || key >> 3 == 0 || key >> 3 > 0x1FFFFFFF) {
            return false;
        }
        *field = (uint32_t)(key >> 3);
        *wireType = (uint32_t)(key & 7);
        return true;
    }

    // A length-delimited field's bytes, as a reader of its own.
    bool Nested(Reader* nested) {
        uint64_t length = 0;
        if (!Varint(&length) || length > (uint64_t)(end - at)) {
            return false;
        }
        *nested = {at, at + length};
        at += length;
        return true;
    }

    bool Skip(uint32_t wireType) {
        uint64_t value = 0;
        Reader nested = {nullptr, nullptr};
        switch (wireType) {
            case kVarint:
                return Varint(&value);
            case kFixed64:
                if (end - at < 8) {
                    return false;
                }
                at += 8;
                return true;
            case kLengthDelimited:
                return Nested(&nested);
            case kFixed32:
                if (end - at < 4) {
                    return false;
                }
                at += 4;
                return true;
            default:
                return false;  // groups (3, 4) aren't in these messages; 6 and 7 aren't protobuf
        }
    }
};

bool ReadAngle(Reader reader, float out[3]) {
    while (reader.at < reader.end) {
        uint32_t field = 0;
        uint32_t wireType = 0;
        if (!reader.Key(&field, &wireType)) {
            return false;
        }
        if (wireType == kFixed32 && field >= kAngleX && field <= kAngleZ) {
            if (!reader.Float(&out[field - kAngleX])) {
                return false;
            }
        } else if (!reader.Skip(wireType)) {
            return false;
        }
    }
    return true;
}

bool ReadExtra(Reader reader, HudFireBullets* out) {
    while (reader.at < reader.end) {
        uint32_t field = 0;
        uint32_t wireType = 0;
        if (!reader.Key(&field, &wireType)) {
            return false;
        }
        uint64_t varint = 0;
        bool ok = true;
        if (field == kExtraAimPunch && wireType == kLengthDelimited) {
            Reader angle = {nullptr, nullptr};
            ok = reader.Nested(&angle) && ReadAngle(angle, out->aimPunch);
        } else if (field == kExtraAttackTick && wireType == kVarint) {
            ok = reader.Varint(&varint);
            out->attackTick = (int32_t)(uint32_t)varint;  // int32: a negative one is the 64-bit two's complement
        } else if (field == kExtraAttackFrac && wireType == kFixed32) {
            ok = reader.Float(&out->attackFrac);
        } else if (field == kExtraInaccuracyMove && wireType == kFixed32) {
            ok = reader.Float(&out->values.inaccuracyMove);
        } else if (field == kExtraInaccuracyAir && wireType == kFixed32) {
            ok = reader.Float(&out->values.inaccuracyAir);
        } else {
            ok = reader.Skip(wireType);
        }
        if (!ok) {
            return false;
        }
    }
    return true;
}

}  // namespace

int HudFireBulletsEntityIndex(uint32_t player) {
    // CEntityHandle: the index in the low 14 bits; the default (16777215) is the invalid handle.
    int index = (int)(player & 0x3FFF);
    return player == 0xFFFFFF || index == 0x3FFF ? -1 : index;
}

bool HudDecodeFireBullets(const uint8_t* data, size_t size, HudFireBullets* out) {
    *out = HudFireBullets();
    out->values.mode = 0;  // protobuf's default when the field isn't sent
    if (data == nullptr && size > 0) {
        return false;
    }
    Reader reader = {data, data + size};
    while (reader.at < reader.end) {
        uint32_t field = 0;
        uint32_t wireType = 0;
        if (!reader.Key(&field, &wireType)) {
            return false;
        }
        uint64_t varint = 0;
        bool ok = true;
        if (field == kFieldMode && wireType == kVarint) {
            ok = reader.Varint(&varint);
            out->mode = (uint32_t)varint;
            out->values.mode = out->mode == 1 ? 1 : 0;
        } else if (field == kFieldPlayer && wireType == kFixed32) {
            ok = reader.Fixed32(&out->player);
        } else if (field == kFieldInaccuracy && wireType == kFixed32) {
            ok = reader.Float(&out->values.inaccuracy);
        } else if (field == kFieldRecoilIndex && wireType == kFixed32) {
            ok = reader.Float(&out->values.recoilIndex);
        } else if (field == kFieldSpread && wireType == kFixed32) {
            ok = reader.Float(&out->values.spread);
        } else if (field == kFieldItemDef && wireType == kVarint) {
            ok = reader.Varint(&varint);
            out->itemDef = (uint32_t)varint;
        } else if (field == kFieldTick && wireType == kVarint) {
            ok = reader.Varint(&varint);
            out->tick = (int32_t)(uint32_t)varint;
        } else if (field == kFieldExtra && wireType == kLengthDelimited) {
            Reader extra = {nullptr, nullptr};
            ok = reader.Nested(&extra) && ReadExtra(extra, out);
            out->values.hasExtra = true;
        } else {
            ok = reader.Skip(wireType);
        }
        if (!ok) {
            return false;
        }
    }
    return true;
}

void HudFireBulletsStore::Add(const HudFireBullets& record) {
    int index = HudFireBulletsEntityIndex(record.player);
    // The same shot again (a seek played its stretch again): in its place.
    for (int i = 0; i < count_; i++) {
        HudFireBullets& kept = records_[i];
        if (HudFireBulletsEntityIndex(kept.player) == index && kept.tick == record.tick &&
            kept.itemDef == record.itemDef) {
            kept = record;
            isTaken_[i] = false;
            return;
        }
    }
    records_[next_] = record;
    isTaken_[next_] = false;
    next_ = (next_ + 1) % kHudFireBulletsKept;
    count_ = count_ < kHudFireBulletsKept ? count_ + 1 : count_;
}

const HudFireBullets* HudFireBulletsStore::Find(int entityIndex, uint16_t itemDef, int tick, int slack) const {
    const HudFireBullets* best = nullptr;
    int bestDistance = slack + 1;
    for (int i = 0; i < count_; i++) {
        const HudFireBullets& record = records_[i];
        if (HudFireBulletsEntityIndex(record.player) != entityIndex || (itemDef != 0 && record.itemDef != itemDef) ||
            record.tick <= 0) {
            continue;
        }
        int distance = record.tick > tick ? record.tick - tick : tick - record.tick;
        if (distance < bestDistance) {
            best = &record;
            bestDistance = distance;
        }
    }
    return best;
}

void HudFireBulletsStore::Clear() {
    next_ = 0;
    count_ = 0;
    detectedNext_ = 0;
    detectedCount_ = 0;
    watchedFrom_ = INT_MAX;
}

void HudFireBulletsStore::NoteDetected(int entityIndex, int firstTick, int lastTick) {
    detected_[detectedNext_] = {entityIndex, std::min(firstTick, lastTick), std::max(firstTick, lastTick)};
    detectedNext_ = (detectedNext_ + 1) % kHudDetectedShotsKept;
    detectedCount_ = detectedCount_ < kHudDetectedShotsKept ? detectedCount_ + 1 : detectedCount_;
}

bool HudFireBulletsStore::IsClaimed(const HudFireBullets& record) const {
    int index = HudFireBulletsEntityIndex(record.player);
    for (int i = 0; i < detectedCount_; i++) {
        const Detected& shot = detected_[i];
        if (shot.entityIndex == index && record.tick >= shot.first - kHudRecordClaimBefore &&
            record.tick <= shot.last + kHudRecordClaimAfter) {
            return true;
        }
    }
    return false;
}

void HudFireBulletsStore::TakeRecordOnlyShots(int newestTick, std::vector<HudFireBullets>* out) {
    out->clear();
    for (int i = 0; i < count_; i++) {
        const HudFireBullets& record = records_[i];
        if (isTaken_[i] || record.tick > newestTick - kHudRecordOnlyDelayTicks) {
            continue;
        }
        isTaken_[i] = true;
        if (record.tick <= 0 || record.tick < watchedFrom_ || HudFireBulletsEntityIndex(record.player) < 0 ||
            IsClaimed(record)) {
            continue;
        }
        out->push_back(record);
    }
    std::sort(out->begin(), out->end(),
              [](const HudFireBullets& a, const HudFireBullets& b) { return a.tick < b.tick; });
}

int HudRecordOnlyFacts(const HudGameTicks& ticks, const HudFireBullets& record, const HudWeaponSpeed* weapon,
                       bool isShooterDying, HudShotFacts* facts, float* speed) {
    int shotTick = record.tick + 1;
    *facts = HudShotFacts();
    HudFactsFromTicks(ticks, shotTick, weapon, facts);
    facts->hasRecord = true;
    facts->record = record.values;
    const HudGameTick* state = ticks.At(shotTick);
    if (isShooterDying) {
        const HudGameTick* before = ticks.At(shotTick - 1);
        const HudGameTick* earlier = ticks.At(shotTick - 2);
        facts->isOnGround = before != nullptr ? before->isOnGround : -1;
        facts->isCrouched = before != nullptr ? before->isCrouched : -1;
        facts->wasOnGround = earlier != nullptr ? earlier->isOnGround : -1;
        facts->hasPenaltyAfter = false;
        facts->modeIndexAfter = -1;
        facts->punchStates = 0;  // the attack time is written on the shot's tick, which the dead pawn's isn't read for
        state = before;
    }
    *speed = state != nullptr && state->hasSpeed ? state->speed : -1.f;
    return shotTick;
}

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
    // (b) Extra's attack time for the punch.
    if (shot.record != nullptr && shot.record->values.hasExtra && shot.record->attackTick > 0) {
        double attack = shot.record->attackTick + (double)shot.record->attackFrac;
        HudPunchStatesAt(ticks.At(shotTick - 1), shot.isShooterDying ? nullptr : ticks.At(shotTick), attack, &facts);
        *source = HudFactsSource::Extra;
    }
    judgement.isOnGround = facts.isOnGround;
    judgement.game = HudJudgeShot(facts, tickInterval);
    return judgement;
}

int HudFireBulletsTickOf(float lastShotTime, float tickInterval) {
    double interval = tickInterval > 0.f ? tickInterval : 1.0 / 64.0;
    return (int)std::floor(lastShotTime / interval);
}
