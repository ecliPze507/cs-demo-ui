#include "hud_history_file.h"

#include <cstring>
#ifdef _WIN32
#include <share.h>
#endif

static const char kMagic[8] = {'H', 'U', 'D', 'H', 'I', 'S', 'T', '\0'};
constexpr uint32_t kHeaderSize = 96;
constexpr uint32_t kPlayerEntrySize = 64;
constexpr int kNameOffset = 16;
constexpr int kNameSize = 48;
constexpr int kMapNameOffset = 56;
constexpr int kMapNameSize = 32;
// More than any demo has (a match has 10 players, a long one with substitutes a few more).
constexpr uint32_t kMaxPlayers = 256;

static uint16_t U16(const uint8_t* p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t U32(const uint8_t* p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint64_t U64(const uint8_t* p) { return (uint64_t)U32(p) | (uint64_t)U32(p + 4) << 32; }

static float F32(const uint8_t* p) {
    uint32_t bits = U32(p);
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static int TriState(int bits) { return bits == 2 ? 1 : bits == 1 ? 0 : -1; }

static std::string FixedString(const uint8_t* p, int size) {
    int length = 0;
    while (length < size && p[length] != 0) {
        length++;
    }
    return std::string((const char*)p, length);
}

static bool Seek(std::FILE* file, int64_t offset) {
#ifdef _WIN32
    return _fseeki64(file, offset, SEEK_SET) == 0;
#else
    return fseeko(file, (off_t)offset, SEEK_SET) == 0;
#endif
}

HudFileRecord HudDecodeHistoryRecord(const uint8_t* bytes, uint32_t version) {
    HudFileRecord record;
    uint8_t flags = bytes[20];
    uint8_t state = bytes[21];
    record.isPresent = (flags & 1) != 0;
    record.isAlive = (flags & 2) != 0;
    record.hasVelocity = (flags & 4) != 0;
    record.hasButtons = (flags & 8) != 0;
    record.hasModifier = (flags & 16) != 0;
    record.isHit = (flags & 32) != 0;
    record.isInMatch = version < 3 || (flags & 64) != 0;
    record.vx = F32(bytes);
    record.vy = F32(bytes + 4);
    record.buttons = U64(bytes + 8);
    record.itemDef = U16(bytes + 16);
    record.pawnIndex = U16(bytes + 18);
    record.isOnGround = TriState(state & 3);
    record.isScoped = TriState(state >> 2 & 3);
    record.weaponMode = TriState(state >> 4 & 3);
    record.isCrouched = version >= 4 ? TriState(state >> 6 & 3) : -1;
    record.shots = bytes[22];
    return record;
}

HudHistoryFile::~HudHistoryFile() { Close(); }

void HudHistoryFile::Close() {
    if (file_ != nullptr) {
        std::fclose(file_);
        file_ = nullptr;
    }
    players_.clear();
    tickCount_ = 0;
}

bool HudHistoryFile::Open(const char* path, std::string* error) {
    Close();
    auto fail = [&](const char* reason) {
        if (error != nullptr) {
            *error = reason;
        }
        Close();
        return false;
    };

#ifdef _WIN32
    // Shared, so the launcher can still remove an older file while the game reads this one.
    file_ = _fsopen(path, "rb", _SH_DENYNO);
#else
    file_ = std::fopen(path, "rb");
#endif
    if (file_ == nullptr) {
        return fail("can't be opened");
    }

    uint8_t header[kHeaderSize];
    if (std::fread(header, 1, sizeof(header), file_) != sizeof(header)) {
        return fail("too short for its header");
    }
    if (memcmp(header, kMagic, sizeof(kMagic)) != 0) {
        return fail("not a history file");
    }
    uint32_t version = U32(header + 8);
    if (version < kHudHistoryFileOldestVersion || version > kHudHistoryFileVersion) {
        return fail("another version of the history file");
    }
    version_ = version;
    headerSize_ = U32(header + 12);
    playerEntrySize_ = U32(header + 16);
    uint32_t recordSize = U32(header + 20);
    uint32_t playerCount = U32(header + 24);
    firstTick_ = (int)U32(header + 28);
    tickCount_ = (int)U32(header + 32);
    tickInterval_ = F32(header + 36);
    demoSize_ = U64(header + 40);
    flags_ = U32(header + 48);
    mapName_ = FixedString(header + kMapNameOffset, kMapNameSize);
    if (headerSize_ < kHeaderSize || playerEntrySize_ < kPlayerEntrySize || recordSize != kHudHistoryRecordSize ||
        playerCount == 0 || playerCount > kMaxPlayers || tickCount_ <= 0 ||
        !(tickInterval_ > 0.f && tickInterval_ < 1.f)) {
        return fail("header out of range");
    }

    std::vector<uint8_t> entry(playerEntrySize_);
    if (!Seek(file_, headerSize_)) {
        return fail("can't be read");
    }
    for (uint32_t i = 0; i < playerCount; i++) {
        if (std::fread(entry.data(), 1, entry.size(), file_) != entry.size()) {
            return fail("cut short in its player table");
        }
        Player player;
        player.steamId = U64(entry.data());
        player.controllerIndex = (int)U32(entry.data() + 8);
        player.name = FixedString(entry.data() + kNameOffset, kNameSize);
        players_.push_back(player);
    }

    // The last record must be there: the generator renames the file only once it's written in full.
    int64_t end = (int64_t)headerSize_ + (int64_t)playerCount * playerEntrySize_ +
                  (int64_t)playerCount * tickCount_ * kHudHistoryRecordSize;
    uint8_t last[kHudHistoryRecordSize];
    if (!Seek(file_, end - kHudHistoryRecordSize) || std::fread(last, 1, sizeof(last), file_) != sizeof(last)) {
        return fail("cut short in its records");
    }
    return true;
}

int HudHistoryFile::FindPlayer(uint64_t steamId, int controllerIndex) const {
    for (size_t i = 0; i < players_.size(); i++) {
        const Player& player = players_[i];
        if (steamId != 0 ? player.steamId == steamId
                         : player.steamId == 0 && player.controllerIndex == controllerIndex) {
            return (int)i;
        }
    }
    return -1;
}

bool HudHistoryFile::Read(int player, int from, int to, std::vector<HudFileRecord>* out) const {
    out->clear();
    if (file_ == nullptr || player < 0 || player >= (int)players_.size() || to < from) {
        return false;
    }
    out->resize((size_t)(to - from + 1));
    int first = from > firstTick_ ? from : firstTick_;
    int last = to < LastTick() ? to : LastTick();
    if (first > last) {
        return true;
    }

    int64_t records = (int64_t)headerSize_ + (int64_t)players_.size() * playerEntrySize_;
    int64_t offset = records + ((int64_t)player * tickCount_ + (first - firstTick_)) * kHudHistoryRecordSize;
    size_t count = (size_t)(last - first + 1);
    std::vector<uint8_t> bytes(count * kHudHistoryRecordSize);
    if (!Seek(file_, offset) || std::fread(bytes.data(), 1, bytes.size(), file_) != bytes.size()) {
        out->clear();
        return false;
    }
    for (size_t i = 0; i < count; i++) {
        (*out)[(size_t)(first - from) + i] = HudDecodeHistoryRecord(bytes.data() + i * kHudHistoryRecordSize, version_);
    }
    return true;
}
