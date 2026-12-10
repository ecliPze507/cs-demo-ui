#define _CRT_SECURE_NO_WARNINGS
#include "index_dump.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "hud_history_file.h"
#include "hud_kills.h"
#include "hud_shot_index.h"

int RunIndexDump(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: hud_tests --index file.hudhist [out.csv [kills.csv]]\n");
        return 2;
    }
    HudHistoryFile file;
    std::string error;
    if (!file.Open(argv[2], &error)) {
        fprintf(stderr, "%s: %s\n", argv[2], error.c_str());
        return 1;
    }
    if (argc > 4) {
        FILE* kills = fopen(argv[4], "w");
        if (kills == nullptr) {
            fprintf(stderr, "%s can't be written\n", argv[4]);
            return 1;
        }
        fprintf(kills,
                "file_tick,killer_steamid,killer_controller,victim_steamid,victim_controller,in_match,item_def,"
                "last_shot_tick,shot_tick,shot_speed,shot_threshold\n");
        std::vector<std::vector<int>> shotTicks;
        HudPlayerShotTicks(file, &shotTicks);
        const std::vector<int> noShots;
        for (const HudFileKill& kill : file.Kills()) {
            fprintf(kills, "%d", kill.tick);
            for (int row : {kill.killer, kill.victim}) {
                bool isPlayer = row >= 0 && row < file.PlayerCount();
                fprintf(kills, ",%llu,%d", isPlayer ? (unsigned long long)file.PlayerSteamId(row) : 0ull,
                        isPlayer ? file.PlayerControllerIndex(row) : -1);
            }
            fprintf(kills, ",%d,%u", (kill.flags & kHudKillInMatch) != 0 ? 1 : 0, (unsigned)kill.itemDef);
            bool hasKiller = kill.killer >= 0 && kill.killer < (int)shotTicks.size();
            const std::vector<int>& ticks = hasKiller ? shotTicks[(size_t)kill.killer] : noShots;
            auto after = std::upper_bound(ticks.begin(), ticks.end(), kill.tick);
            HudKillShot shot = hasKiller ? HudKillShotOf(file, kill, ticks) : HudKillShot();
            fprintf(kills, ",%d,%d,%.3f,%.3f\n", after != ticks.begin() ? *std::prev(after) : -1, shot.fileTick,
                    shot.speed, shot.hasThreshold ? shot.threshold : -1.f);
        }
        fclose(kills);
    }
    FILE* out = argc > 3 ? fopen(argv[3], "w") : stdout;
    if (out == nullptr) {
        fprintf(stderr, "%s can't be written\n", argv[3]);
        return 1;
    }
    fprintf(out,
            "steamid,controller,file_tick,item_def,in_match,verdict,source,cause,cause_ticks,shots,punched,punch_deg,"
            "accurate_before,until_accurate,punch_shot_ms,punch_early_ms,punch_gone_ms,in_duel\n");
    std::vector<HudIndexedBurst> bursts;
    int total = 0;
    for (int player = 0; player < file.PlayerCount(); player++) {
        if (!HudIndexBursts(file, player, &bursts)) {
            fprintf(stderr, "player %d can't be read\n", player);
            return 1;
        }
        std::vector<int> duel = HudDuelBadShotTicks(bursts, file.Kills(), player, file.TickInterval());
        for (const HudIndexedBurst& b : bursts) {
            fprintf(out, "%llu,%d,%d,%u,%d,%s,%s,%s,%d,%d,%d,%.4f,%d,%d",
                    (unsigned long long)file.PlayerSteamId(player), file.PlayerControllerIndex(player), b.tick,
                    (unsigned)b.itemDef, b.isInMatch, HudShotVerdictName(b.verdict),
                    HudVerdictSourceName(b.isFromRecord), HudFreshCauseName(b.freshCause), b.freshTicks, b.burstShots,
                    b.isPunched, b.punchDegrees, b.ticksAccurateBefore, b.ticksUntilAccurate);
            if (b.hasPunchTimes) {
                fprintf(out, ",%.2f,%.2f,%.2f", b.punchShotTicks * kHudPunchTickMs, HudPunchCleanInMs(b),
                        b.punchGoneTicks * kHudPunchTickMs);
            } else {
                fputs(",,,", out);
            }
            fprintf(out, ",%d\n", std::binary_search(duel.begin(), duel.end(), b.tick) ? 1 : 0);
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
