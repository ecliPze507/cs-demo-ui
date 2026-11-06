// hud_tests.exe --index file.hudhist [out.csv]: every player's bursts in a history file as the HUD indexes them
// (hud_shot_index.h, the ◁ ▷ steps and the launcher's summary), one CSV row per burst's first shot, for comparing the
// HUD's verdicts (Rule V, F and P, hud_game_shot.h) with the shot report's on the same demo without starting CS2.
// fopen: the path is the caller's, written once.
#define _CRT_SECURE_NO_WARNINGS
#include "index_dump.h"

#include <cstdio>
#include <string>
#include <vector>

#include "hud_history_file.h"
#include "hud_shot_index.h"

int RunIndexDump(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: hud_tests --index file.hudhist [out.csv]\n");
        return 2;
    }
    HudHistoryFile file;
    std::string error;
    if (!file.Open(argv[2], &error)) {
        fprintf(stderr, "%s: %s\n", argv[2], error.c_str());
        return 1;
    }
    FILE* out = argc > 3 ? fopen(argv[3], "w") : stdout;
    if (out == nullptr) {
        fprintf(stderr, "%s can't be written\n", argv[3]);
        return 1;
    }
    fprintf(out,
            "steamid,controller,file_tick,item_def,in_match,verdict,source,cause,cause_ticks,shots,punched,punch_deg,"
            "accurate_before,until_accurate,punch_shot_ms,punch_early_ms,punch_gone_ms\n");
    std::vector<HudIndexedBurst> bursts;
    int total = 0;
    for (int player = 0; player < file.PlayerCount(); player++) {
        if (!HudIndexBursts(file, player, &bursts)) {
            fprintf(stderr, "player %d can't be read\n", player);
            return 1;
        }
        for (const HudIndexedBurst& b : bursts) {
            fprintf(out, "%llu,%d,%d,%u,%d,%s,%s,%s,%d,%d,%d,%.4f,%d,%d",
                    (unsigned long long)file.PlayerSteamId(player), file.PlayerControllerIndex(player), b.fileTick,
                    (unsigned)b.itemDef, b.isInMatch, HudShotVerdictName(b.verdict),
                    HudVerdictSourceName(b.isFromRecord), HudFreshCauseName(b.freshCause), b.freshTicks, b.shots,
                    b.isPunched, b.punchDegrees, b.ticksAccurateBefore, b.ticksUntilAccurate);
            // A punched shot's times after the hit (ms): the shot, how long before clean it came, and gone.
            if (b.hasPunchTimes) {
                fprintf(out, ",%.2f,%.2f,%.2f", b.punchShotTicks * kHudPunchTickMs,
                        (b.punchCleanTicks - b.punchShotTicks) * kHudPunchTickMs, b.punchGoneTicks * kHudPunchTickMs);
            } else {
                fputs(",,,", out);
            }
            fputs("\n", out);
            total++;
        }
    }
    if (out != stdout) {
        fclose(out);
    }
    fprintf(stderr, "%s: version %u, %s, %d players, %d bursts\n", argv[2], file.Version(),
            file.HasShotTable() ? "shot table" : "no shot table", file.PlayerCount(), total);
    return 0;
}
