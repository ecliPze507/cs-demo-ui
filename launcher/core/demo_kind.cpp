#include "demo_kind.h"

#include <cstring>

DemoGame DemoGameOf(const std::string& header) {
    if (header.compare(0, kDemoMagicBytes, std::string("PBDEMS2\0", kDemoMagicBytes)) == 0) {
        return DemoGame::Cs2;
    }
    if (header.compare(0, kDemoMagicBytes, std::string("HL2DEMO\0", kDemoMagicBytes)) != 0) {
        return DemoGame::Unknown;
    }
    if (header.size() < kDemoHeaderBytes) {
        return DemoGame::Unknown;
    }
    const char* folder = header.data() + kDemoGameFolderOffset;
    return strncmp(folder, "csgo", 5) == 0 ? DemoGame::Csgo : DemoGame::OtherSource1;
}

const char* DemoGameName(DemoGame game) {
    switch (game) {
        case DemoGame::Cs2:
            return "CS2";
        case DemoGame::Csgo:
            return "CS:GO";
        case DemoGame::OtherSource1:
            return "another Source game";
        default:
            return "unknown";
    }
}
