#include "hud_csv.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "convars.h"
#include "hud_panel_model.h"
#include "hud_shots.h"
#include "hud_state.h"
#include "hud_weapon.h"
#include "icvar.h"
#include "log.h"

constexpr const char* kCsvFileName = "hud-ticks.csv";
constexpr const char* kProbeFileName = "hud-players.csv";
constexpr const char* kFramesFileName = "hud-frames.csv";
constexpr const char* kUndrawnFileName = "hud-undrawn.csv";
constexpr const char* kShotsFileName = "hud-shots.csv";
constexpr const char* kGraphFileName = "hud-graph.csv";
constexpr int kFlushEveryRows = 32;

static bool isEnabled = false;
static bool hasCheckedEnvironment = false;
static FILE* file = NULL;
static FILE* probeFile = NULL;
static FILE* framesFile = NULL;
static FILE* undrawnFile = NULL;
static FILE* shotsFile = NULL;
static FILE* graphFile = NULL;
static int graphDumps = 0;
static int lastWrittenTick = -1;
static int unwrittenShots = 0;
static char unwrittenShotList[256] = {};
static int lastProbedTick = -1;
static int rowsSinceFlush = 0;
static int probeRowsSinceFlush = 0;
static int frameRowsSinceFlush = 0;
static CachedConVar demoPredictConVar = {"cl_demo_predict"};

static void SetHudCsvEnabled(bool enabled) {
    isEnabled = enabled;
    if (!enabled) {
        if (file != NULL) {
            fclose(file);
            file = NULL;
        }
        if (probeFile != NULL) {
            fclose(probeFile);
            probeFile = NULL;
        }
        if (framesFile != NULL) {
            fclose(framesFile);
            framesFile = NULL;
        }
        if (undrawnFile != NULL) {
            fclose(undrawnFile);
            undrawnFile = NULL;
        }
        if (shotsFile != NULL) {
            fclose(shotsFile);
            shotsFile = NULL;
        }
        if (graphFile != NULL) {
            fclose(graphFile);
            graphFile = NULL;
        }
        Log("HUD CSV: closed");
    }
}

static void OnHudCsvChanged(CConVar<bool>* convar, CSplitScreenSlot slot, const bool* newValue, const bool* oldValue) {
    SetHudCsvEnabled(*newValue);
    Log("HUD CSV %s", *newValue ? "enabled" : "disabled");
}

static CConVar<bool> hud_csv("hud_csv", FCVAR_RELEASE,
                             "Writes what the HUD reads, one row per demo tick, to hud-ticks.csv next to cs2.exe. 1 to "
                             "enable.",
                             false, OnHudCsvChanged);

static bool OpenFile() {
    if (file != NULL) {
        return true;
    }

    file = fopen(kCsvFileName, "w");
    if (file == NULL) {
        Log("HUD CSV: %s can't be opened", kCsvFileName);
        isEnabled = false;
        return false;
    }

    fputs(
        "demo_tick,paused,timescale,skipping,steamid,controller,pawn,alive,x,y,z,sim_time,interp_frame,"
        "server_vx,server_vy,server_vz,client_vx,client_vy,client_vz,abs_vx,abs_vy,abs_vz,"
        "speed_networked,speed_delta,speed,speed_source,networked_trusted,"
        "weapon_def,weapon_class,weapon_known,weapon_category,weapon_mode,is_scoped,mode_index,max_speed,threshold,"
        "shows_threshold,above_threshold,accuracy_penalty,velocity_modifier,buttons,network_position,buttons_valid,"
        "demo_predict,keys_tick,on_ground,shots,shot_verdict,burst_tick,burst_verdict,timing_ticks,timing_text,"
        "live_state,distance_text,round,round_accurate,round_total,demo_accurate,demo_total,partial_round,warmup,"
        "shot_threshold,shot_ticks,is_hit,burst_by_hit,modifier_tick,shot_cause,shot_cause_ms,shot_punch_deg,"
        "shot_punched,shot_source,shot_punch_early_ms,shot_punch_gone_ms\n",
        file);
    Log("HUD CSV: writing %s", kCsvFileName);
    return true;
}

bool HudCsvIsEnabled() { return isEnabled; }

void HudCsvOnFrameStart() {
    if (!hasCheckedEnvironment) {
        hasCheckedEnvironment = true;
        const char* value = getenv("HUD_CSV");
        if (value != NULL && strcmp(value, "1") == 0) {
            SetHudCsvEnabled(true);
            Log("HUD CSV enabled by HUD_CSV=1");
        }
    }
}

static void WriteVector(bool has, const float* v) {
    if (has) {
        fprintf(file, ",%.3f,%.3f,%.3f", v[0], v[1], v[2]);
    } else {
        fputs(",,,", file);
    }
}

static void WriteOptionalFloatTo(FILE* to, bool has, float value) {
    if (has) {
        fprintf(to, ",%.4f", value);
    } else {
        fputs(",", to);
    }
}

static void WriteOptionalFloat(bool has, float value) { WriteOptionalFloatTo(file, has, value); }

void HudCsvWriteRow(const HudSnapshot& s) {
    if (!isEnabled || !s.isValid) {
        return;
    }
    // One row per tick: shots seen on a frame that repeats the tick go into the next row.
    if (s.tick == lastWrittenTick || !OpenFile()) {
        unwrittenShots += s.shots;
        size_t used = strlen(unwrittenShotList);
        snprintf(unwrittenShotList + used, sizeof(unwrittenShotList) - used, "%s", s.shotList);
        return;
    }
    lastWrittenTick = s.tick;
    int shots = s.shots + unwrittenShots;
    unwrittenShots = 0;

    fprintf(file, "%d,%d,%.3f,%d,%llu,%d,%d,%d,%.3f,%.3f,%.3f", s.tick, s.isPaused, s.timeScale, s.isSkipping,
            (unsigned long long)s.steamId, s.controllerIndex, s.pawnIndex, s.isAlive, s.position[0], s.position[1],
            s.position[2]);
    WriteOptionalFloat(s.hasSimulationTime, s.simulationTime);
    fprintf(file, ",%d", s.interpolationFrame);
    WriteVector(s.hasServerVelocity, s.serverVelocity);
    WriteVector(s.hasClientVelocity, s.clientVelocity);
    WriteVector(s.hasAbsVelocity, s.absVelocity);
    WriteOptionalFloat(s.velocity.networkedSpeed >= 0.f, s.velocity.networkedSpeed);
    WriteOptionalFloat(s.velocity.deltaSpeed >= 0.f, s.velocity.deltaSpeed);
    fprintf(file, ",%.3f,%s,%d", s.velocity.speed, HudSpeedSourceName(s.velocity.source),
            s.velocity.isNetworkedTrusted);
    fprintf(file, ",%d,%s,%d,%s,%d,%d,%d", s.weaponDefinitionIndex,
            s.weaponClassName != nullptr ? s.weaponClassName : "", s.isWeaponKnown,
            HudWeaponCategoryName(s.weaponCategory), s.weaponMode, s.isScoped, s.modeIndex);
    WriteOptionalFloat(s.isWeaponKnown, s.maxSpeed);
    WriteOptionalFloat(s.isWeaponKnown, s.threshold);
    // moving: over the threshold and its slack; a borderline speed is neither (live_state says which).
    fprintf(file, ",%d,%d", s.showsThreshold,
            s.isWeaponKnown && HudSpeedAccuracyFor(s.velocity.speed, s.threshold) == HudSpeedAccuracy::Moving);
    WriteOptionalFloat(s.hasAccuracyPenalty, s.accuracyPenalty);
    WriteOptionalFloat(s.hasVelocityModifier, s.velocityModifier);
    fprintf(file, ",%llu,%d,%d", (unsigned long long)s.buttons, s.isNetworkPosition, s.hasButtons);
    // TrueView: T3 compares runs with cl_demo_predict 0 and 2.
    int64_t demoPredict = 0;
    if (ReadConVarInt64(demoPredictConVar, &demoPredict)) {
        fprintf(file, ",%lld", (long long)demoPredict);
    } else {
        fputs(",", file);
    }
    fprintf(file, ",%d,%d,%d", s.keysTick, s.isOnGround, shots);
    // The panel's verdict for those shots, for guns only: as the shot row judged them (the game's record, or the speed
    // rule by the limit they were fired with, the tick before's).
    const char* verdict =
        s.hasShotAdded ? HudShotVerdictName(s.shotAdded.verdict)
        : shots > 0 && s.shotLimit.hasThreshold
            ? HudShotVerdictName(HudShotVerdictFor(s.velocity.speed, s.shotLimit.threshold, s.isOnGround))
            : "";
    fprintf(file, ",%s", verdict);
    // What the panel shows (measurement spec G3): the shot row's burst and its timing, the word and the distance.
    fprintf(file, ",%d,%s,%d,%s,%s,%s", s.burstTick, s.burstTick >= 0 ? HudShotVerdictName(s.burstVerdict) : "",
            s.timingTicks, s.timingText, HudLiveStateName(s.liveState), s.distanceText);
    // The first-shot count shown (measurement spec G12).
    const HudFirstShotCounts& counts = s.firstShots;
    fprintf(file, ",%d,%d,%d,%d,%d,%d,%d", s.round, counts.roundAccurate, counts.roundTotal, counts.demoAccurate,
            counts.demoTotal, counts.isPartialRound, counts.isWarmup);
    WriteOptionalFloat(s.shotLimit.hasThreshold, s.shotLimit.threshold);
    // Each shot the panel took on this frame, on its own tick (G15): "tick:verdict" separated by spaces.
    fprintf(file, ",%s%s", unwrittenShotList, s.shotList);
    // A hit on this tick (the velocity modifier dropped, hud_hits.h), and whether the shot row's stop was one.
    // And the tick of the modifier reading's own state (hud_hits.h): TrueView hands some over ahead of the tick shown.
    fprintf(file, ",%d,%d,%d", s.isHit, s.isBurstStopFromHit, s.velocityModifierTick);
    // Those shots by the game's own record (hud_game_shot.h): a recovering shot's cause and how long before it (ms),
    // the hit punch's offset in degrees and whether it left the spread cone, and what decided the verdict (fb or
    // speed). Empty without shots on the row.
    if (s.hasShotAdded) {
        const HudJudgedShot& added = s.shotAdded;
        fprintf(file, ",%s", HudFreshCauseName(added.freshCause));
        if (s.shotCauseMs >= 0) {
            fprintf(file, ",%d", s.shotCauseMs);
        } else {
            fputs(",", file);
        }
        if (added.hasPunch) {
            fprintf(file, ",%.4f,%d", added.punchDegrees, added.isPunched);
        } else {
            fputs(",,", file);
        }
        fprintf(file, ",%s", HudVerdictSourceName(added.isFromRecord));
        // A punched shot: how long before the punch came within the cone it was fired, and how long after the hit the
        // punch read 0 (ms).
        if (added.hasPunchTimes) {
            fprintf(file, ",%.2f,%.2f\n", (added.punchCleanTicks - added.punchShotTicks) * kHudPunchTickMs,
                    added.punchGoneTicks * kHudPunchTickMs);
        } else {
            fputs(",,\n", file);
        }
    } else {
        fputs(",,,,,,,\n", file);
    }
    unwrittenShotList[0] = '\0';

    if (++rowsSinceFlush >= kFlushEveryRows) {
        rowsSinceFlush = 0;
        fflush(file);
    }
}

void HudCsvWriteFrameRow(const HudSnapshot& s) {
    // Slow motion only, where the panel glides between ticks (measurement spec G4): elsewhere a frame shows its tick.
    if (!isEnabled || !s.isValid || s.isSkipping || !(s.timeScale > 0.f) || s.timeScale > kHudSmoothMaxTimeScale) {
        return;
    }
    if (framesFile == NULL) {
        framesFile = fopen(kFramesFileName, "w");
        if (framesFile == NULL) {
            Log("HUD CSV: %s can't be opened", kFramesFileName);
            return;
        }
        fputs(
            "demo_tick,paused,timescale,steamid,tick_fraction,previous_speed,speed,drawn_speed,threshold,"
            "shows_threshold,on_ground,live_state,distance_text\n",
            framesFile);
        Log("HUD CSV: writing %s", kFramesFileName);
    }

    fprintf(framesFile, "%d,%d,%.3f,%llu,%.4f,%.3f,%.3f,%.3f", s.tick, s.isPaused, s.timeScale,
            (unsigned long long)s.steamId, s.tickFraction, s.previousSpeed, s.velocity.speed, s.drawnSpeed);
    WriteOptionalFloatTo(framesFile, s.isWeaponKnown, s.threshold);
    fprintf(framesFile, ",%d,%d,%s,%s\n", s.isWeaponKnown && s.showsThreshold, s.isOnGround,
            HudLiveStateName(s.liveState), s.distanceText);
    if (++frameRowsSinceFlush >= kFlushEveryRows) {
        frameRowsSinceFlush = 0;
        fflush(framesFile);
    }
}

void HudCsvWriteShotRow(const HudShotRow& row) {
    if (!isEnabled) {
        return;
    }
    if (shotsFile == NULL) {
        shotsFile = fopen(kShotsFileName, "w");
        if (shotsFile == NULL) {
            Log("HUD CSV: %s can't be opened", kShotsFileName);
            return;
        }
        fputs(
            "demo_tick,steamid,round,shots,speed,threshold,on_ground,verdict,source,record,last_shot_time,sim_time,"
            "tick_read,verdict_source,cause,facts\n",
            shotsFile);
        Log("HUD CSV: writing %s", kShotsFileName);
    }
    fprintf(shotsFile, "%d,%llu,%d,%d", row.tick, (unsigned long long)row.steamId, row.round, row.shots);
    WriteOptionalFloatTo(shotsFile, row.speed >= 0.f, row.speed);
    fprintf(shotsFile, ",%.4f,%d,%s,%s,%s", row.threshold, row.isOnGround, row.verdict, row.source, row.record);
    WriteOptionalFloatTo(shotsFile, row.lastShotTime >= 0.f, row.lastShotTime);
    WriteOptionalFloatTo(shotsFile, row.simulationTime >= 0.f, row.simulationTime);
    fprintf(shotsFile, ",%d,%s,%s,%s\n", row.isTickRead, row.verdictSource != nullptr ? row.verdictSource : "",
            row.cause != nullptr ? row.cause : "", row.facts != nullptr ? row.facts : "");
    fflush(shotsFile);
}

void HudCsvWriteUndrawnRow(int tick, uint64_t steamId, int keysTick, bool hasButtons, uint64_t buttons) {
    if (!isEnabled) {
        return;
    }
    if (undrawnFile == NULL) {
        undrawnFile = fopen(kUndrawnFileName, "w");
        if (undrawnFile == NULL) {
            Log("HUD CSV: %s can't be opened", kUndrawnFileName);
            return;
        }
        fputs("demo_tick,steamid,keys_tick,buttons_valid,buttons\n", undrawnFile);
        Log("HUD CSV: writing %s", kUndrawnFileName);
    }
    fprintf(undrawnFile, "%d,%llu,%d,%d,%llu\n", tick, (unsigned long long)steamId, keysTick, hasButtons,
            (unsigned long long)buttons);
    fflush(undrawnFile);
}

bool HudCsvIsProbing(int tick) {
    if (!isEnabled || tick == lastProbedTick) {
        return false;
    }

    if (probeFile == NULL) {
        probeFile = fopen(kProbeFileName, "w");
        if (probeFile == NULL) {
            Log("HUD CSV: %s can't be opened", kProbeFileName);
            return false;
        }
        fputs(
            "demo_tick,steamid,pawn,x,y,z,server_vx,server_vy,server_vz,interp_frame,weapon_class,weapon_mode,"
            "is_scoped,sim_time,buttons,buttons_valid\n",
            probeFile);
        Log("HUD CSV: writing %s", kProbeFileName);
    }

    lastProbedTick = tick;
    return true;
}

void HudCsvWriteProbeRow(const HudProbeRow& row) {
    if (probeFile == NULL) {
        return;
    }

    fprintf(probeFile, "%d,%llu,%d,%.3f,%.3f,%.3f", row.tick, (unsigned long long)row.steamId, row.pawnIndex,
            row.position[0], row.position[1], row.position[2]);
    if (row.hasServerVelocity) {
        fprintf(probeFile, ",%.3f,%.3f,%.3f", row.serverVelocity[0], row.serverVelocity[1], row.serverVelocity[2]);
    } else {
        fputs(",,,", probeFile);
    }
    fprintf(probeFile, ",%d,%s,%d,%d", row.interpolationFrame,
            row.weaponClassName != nullptr ? row.weaponClassName : "", row.weaponMode, row.isScoped);
    if (row.hasSimulationTime) {
        fprintf(probeFile, ",%.4f", row.simulationTime);
    } else {
        fputs(",", probeFile);
    }
    fprintf(probeFile, ",%llu,%d\n", (unsigned long long)row.buttons, row.hasButtons);

    if (++probeRowsSinceFlush >= kFlushEveryRows * 10) {
        probeRowsSinceFlush = 0;
        fflush(probeFile);
    }
}

void HudCsvOnDemoStopped() {
    lastWrittenTick = -1;
    unwrittenShots = 0;
    unwrittenShotList[0] = '\0';
    lastProbedTick = -1;
    if (file != NULL) {
        fflush(file);
    }
    if (probeFile != NULL) {
        fflush(probeFile);
    }
    if (framesFile != NULL) {
        fflush(framesFile);
    }
    if (undrawnFile != NULL) {
        fflush(undrawnFile);
    }
    if (shotsFile != NULL) {
        fflush(shotsFile);
    }
    if (graphFile != NULL) {
        fflush(graphFile);
    }
}

void HudCsvWriteGraphDump(const char* reason, int frameTick, uint64_t steamId, const HudSpeedHistory& history,
                          const HudShotTracker& tracker) {
    if (!isEnabled) {
        return;
    }
    if (graphFile == NULL) {
        graphFile = fopen(kGraphFileName, "w");
        if (graphFile == NULL) {
            Log("HUD CSV: %s can't be opened", kGraphFileName);
            return;
        }
        fputs(
            "dump,reason,frame_tick,steamid,kind,tick,speed,fraction,has_zone,has_buttons,on_ground,buttons,accuracy,"
            "drawn,verdict,threshold,burst_shots,accurate_before,until_accurate,tick_read,hit,by_hit\n",
            graphFile);
        Log("HUD CSV: writing %s", kGraphFileName);
    }

    // %.9g writes a float so it reads back bit for bit.
    int dump = ++graphDumps;
    unsigned long long player = (unsigned long long)steamId;
    if (!history.IsEmpty()) {
        int newest = history.NewestTick();
        for (int tick = newest - kHudHistoryTicks + 1; tick <= newest; tick++) {
            const HudHistorySample* sample = history.At(tick);
            if (sample == NULL) {
                continue;
            }
            fprintf(graphFile, "%d,%s,%d,%llu,sample,%d,%.9g,%.9g,%d,%d,%d,%llu,%d,%d,,,,,,,%d,\n", dump, reason,
                    frameTick, player, sample->tick, sample->speed, sample->fraction, sample->hasZone,
                    sample->hasButtons, sample->isOnGround, (unsigned long long)sample->buttons, (int)sample->accuracy,
                    sample->isDrawn, sample->isHit);
        }
    }
    for (int i = 0; i < tracker.MarkerCount(); i++) {
        const HudShotMarker& marker = tracker.Marker(i);
        fprintf(graphFile, "%d,%s,%d,%llu,marker,%d,%.9g,,,,,,,,%s,,,,,,,\n", dump, reason, frameTick, player,
                marker.tick, marker.speed, HudShotVerdictName(marker.verdict));
    }
    const HudShotSummary& summary = tracker.Summary();
    if (summary.hasShot) {
        fprintf(graphFile, "%d,%s,%d,%llu,summary,%d,%.9g,,,,,,,,%s,%.9g,%d,%d,%d,%d,,%d\n", dump, reason, frameTick,
                player, summary.tick, summary.speed, HudShotVerdictName(summary.verdict), summary.threshold,
                summary.burstShots, summary.ticksAccurateBefore, summary.ticksUntilAccurate, summary.isTickRead,
                summary.isStopFromHit);
    }
    fflush(graphFile);
}