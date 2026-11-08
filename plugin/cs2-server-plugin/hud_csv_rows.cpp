#include "hud_csv_rows.h"

#include <cstdio>
#include <initializer_list>

#include "hud_game_shot.h"
#include "hud_panel_model.h"
#include "hud_shots.h"
#include "hud_speed_history.h"
#include "hud_state.h"
#include "hud_velocity.h"
#include "hud_weapon.h"

void HudCsvLine::Add(const char* name, const char* value) {
    if (!names_.empty()) {
        values_ += ',';
    }
    names_.push_back(name);
    values_ += value;
}

void HudCsvLine::Int(const char* name, long long value) {
    char text[32];
    snprintf(text, sizeof(text), "%lld", value);
    Add(name, text);
}

void HudCsvLine::IntIf(const char* name, bool has, long long value) {
    if (has) {
        Int(name, value);
    } else {
        Add(name, "");
    }
}

void HudCsvLine::Unsigned(const char* name, unsigned long long value) {
    char text[32];
    snprintf(text, sizeof(text), "%llu", value);
    Add(name, text);
}

void HudCsvLine::Text(const char* name, const char* value) { Add(name, value != nullptr ? value : ""); }

void HudCsvLine::Number(const char* name, const char* format, double value) {
    char text[64];
    snprintf(text, sizeof(text), format, value);
    Add(name, text);
}

void HudCsvLine::NumberIf(const char* name, bool has, const char* format, double value) {
    if (has) {
        Number(name, format, value);
    } else {
        Add(name, "");
    }
}

std::string HudCsvLine::Header() const {
    std::string header;
    for (const char* name : names_) {
        if (!header.empty()) {
            header += ',';
        }
        header += name;
    }
    return header;
}

static void Vector(HudCsvLine& line, const char* const names[3], bool has, const float* v) {
    for (int i = 0; i < 3; i++) {
        line.NumberIf(names[i], has, "%.3f", v[i]);
    }
}

HudCsvLine HudCsvTickLine(const HudSnapshot& s, const int64_t* demoPredict) {
    static const char* const kPosition[3] = {"x", "y", "z"};
    static const char* const kServer[3] = {"server_vx", "server_vy", "server_vz"};
    static const char* const kClient[3] = {"client_vx", "client_vy", "client_vz"};
    static const char* const kAbs[3] = {"abs_vx", "abs_vy", "abs_vz"};

    HudCsvLine line;
    line.Int("demo_tick", s.tick);
    line.Int("paused", s.isPaused);
    line.Number("timescale", "%.3f", s.timeScale);
    line.Int("skipping", s.isSkipping);
    line.Unsigned("steamid", s.steamId);
    line.Int("controller", s.controllerIndex);
    line.Int("pawn", s.pawnIndex);
    line.Int("alive", s.isAlive);
    Vector(line, kPosition, true, s.position);
    line.NumberIf("sim_time", s.hasSimulationTime, "%.4f", s.simulationTime);
    line.Int("interp_frame", s.interpolationFrame);
    Vector(line, kServer, s.hasServerVelocity, s.serverVelocity);
    Vector(line, kClient, s.hasClientVelocity, s.clientVelocity);
    Vector(line, kAbs, s.hasAbsVelocity, s.absVelocity);
    line.NumberIf("speed_networked", s.velocity.networkedSpeed >= 0.f, "%.4f", s.velocity.networkedSpeed);
    line.NumberIf("speed_delta", s.velocity.deltaSpeed >= 0.f, "%.4f", s.velocity.deltaSpeed);
    line.Number("speed", "%.3f", s.velocity.speed);
    line.Text("speed_source", HudSpeedSourceName(s.velocity.source));
    line.Int("networked_trusted", s.velocity.isNetworkedTrusted);

    line.Int("weapon_def", s.weaponDefinitionIndex);
    line.Text("weapon_class", s.weaponClassName);
    line.Int("weapon_known", s.isWeaponKnown);
    line.Text("weapon_category", HudWeaponCategoryName(s.weaponCategory));
    line.Int("weapon_mode", s.weaponMode);
    line.Int("is_scoped", s.isScoped);
    line.Int("mode_index", s.modeIndex);
    line.NumberIf("max_speed", s.isWeaponKnown, "%.4f", s.maxSpeed);
    line.NumberIf("threshold", s.isWeaponKnown, "%.4f", s.threshold);
    line.Int("shows_threshold", s.showsThreshold);
    // Over the threshold and its slack; a borderline speed is neither (live_state says which).
    line.Int("above_threshold",
             s.isWeaponKnown && HudSpeedAccuracyFor(s.velocity.speed, s.threshold) == HudSpeedAccuracy::Moving);
    line.NumberIf("accuracy_penalty", s.hasAccuracyPenalty, "%.4f", s.accuracyPenalty);
    line.NumberIf("velocity_modifier", s.hasVelocityModifier, "%.4f", s.velocityModifier);
    line.Unsigned("buttons", s.buttons);
    line.Int("network_position", s.isNetworkPosition);
    line.Int("buttons_valid", s.hasButtons);
    // TrueView: T3 compares runs with cl_demo_predict 0 and 2.
    line.IntIf("demo_predict", demoPredict != nullptr, demoPredict != nullptr ? *demoPredict : 0);
    line.Int("keys_tick", s.keysTick);
    // Finding 50: the shown tick from the spectated player's own time, and the network side's newest other tick.
    line.Int("keys_tick_own", s.isKeysTickOwn);
    line.Int("network_tick", s.networkTick);
    line.Int("on_ground", s.isOnGround);

    line.Int("shots", s.shotsTaken);
    // The panel's verdict for those shots, for guns only: as the shot row judged them (the game's record, or the speed
    // rule by the limit they were fired with, the tick before's).
    line.Text("shot_verdict", s.hasShotAdded ? HudShotVerdictName(s.shotAdded.verdict) : "");
    // What the panel shows (measurement spec G3): the shot row's burst and its timing, the word and the distance.
    line.Int("burst_tick", s.burstTick);
    line.Text("burst_verdict", s.burstTick >= 0 ? HudShotVerdictName(s.burstVerdict) : "");
    line.Int("timing_ticks", s.timingTicks);
    line.Text("timing_text", s.timingText);
    line.Text("live_state", HudLiveStateName(s.liveState));
    line.Text("distance_text", s.distanceText);
    // The first-shot count shown (measurement spec G12).
    line.Int("round", s.round);
    line.Int("round_accurate", s.firstShots.roundAccurate);
    line.Int("round_total", s.firstShots.roundTotal);
    line.Int("demo_accurate", s.firstShots.demoAccurate);
    line.Int("demo_total", s.firstShots.demoTotal);
    line.Int("partial_round", s.firstShots.isPartialRound);
    line.Int("warmup", s.firstShots.isWarmup);
    // The tick before's limit. A shot with a record is judged by its mode's (finding 49), in the shots log's threshold.
    line.NumberIf("shot_threshold", s.shotLimit.hasThreshold, "%.4f", s.shotLimit.threshold);
    // Each shot the panel took, on its own tick (G15): "tick:verdict" separated by spaces.
    line.Text("shot_ticks", s.shotList);
    // A hit on this tick (hud_hits.h), whether the shot row's stop was one, and the tick of the modifier reading's own
    // state: TrueView hands some over ahead of the tick shown.
    line.Int("is_hit", s.isHit);
    line.Int("burst_by_hit", s.isBurstStopFromHit);
    line.Int("modifier_tick", s.velocityModifierTick);
    // The modifier on the tick shown: the panel's "TAGGED, slowed to N%" while under 1.
    line.Number("shown_modifier", "%.4f", s.shownModifier);
    // A hit's aim punch time, the "+26 ms" over its mark (HudHitPunchMsAt); empty without a hit or while unknown.
    line.IntIf("hit_punch_ms", s.hitPunchMs >= 0, s.hitPunchMs);

    // The shot row's shots on this tick by the game's own record (hud_game_shot.h): a recovering shot's cause and how
    // long before it (ms), the hit punch's offset in degrees and whether it left the spread cone, what decided the
    // verdict, and for a punched shot how long after it the punch came within the cone and after the hit it read 0.
    const HudJudgedShot& added = s.shotAdded;
    const bool hasPunch = s.hasShotAdded && added.hasPunch;
    const bool hasPunchTimes = s.hasShotAdded && added.hasPunchTimes;
    line.Text("shot_cause", s.hasShotAdded ? HudFreshCauseName(added.freshCause) : "");
    line.IntIf("shot_cause_ms", s.hasShotAdded && s.shotCauseMs >= 0, s.shotCauseMs);
    line.NumberIf("shot_punch_deg", hasPunch, "%.4f", added.punchDegrees);
    line.IntIf("shot_punched", hasPunch, added.isPunched);
    line.Text("shot_source", s.hasShotAdded ? HudVerdictSourceName(added.isFromRecord) : "");
    line.NumberIf("shot_punch_early_ms", hasPunchTimes, "%.2f", HudPunchCleanInMs(added));
    line.NumberIf("shot_punch_gone_ms", hasPunchTimes, "%.2f", added.punchGoneTicks * kHudPunchTickMs);
    // They hurt an enemy (the history file's, version 7): the graph's white line. Empty when unknown.
    line.IntIf("shot_hits_enemy", s.hasShotAdded && added.hitsEnemy >= 0, added.hitsEnemy);
    // The player's tick (TrueView, hud_player_clock.h), and what the panel shows there from the history file. Empty
    // panel columns: the panel is live, on the tick shown.
    line.Int("player_tick", s.playerTick);
    const bool isFollowing = s.panelTick >= 0;
    line.Int("panel_tick", s.panelTick);
    line.NumberIf("panel_speed", isFollowing, "%.3f", s.panelSpeed);
    line.IntIf("panel_buttons", isFollowing, (long long)s.panelButtons);
    line.IntIf("panel_on_ground", isFollowing, s.panelOnGround);
    line.NumberIf("panel_modifier", isFollowing, "%.4f", s.panelModifier);
    line.IntIf("panel_burst_tick", isFollowing, s.panelBurstTick);
    line.Text("panel_burst_verdict",
              isFollowing && s.panelBurstTick >= 0 ? HudShotVerdictName(s.panelBurstVerdict) : "");
    return line;
}

HudCsvLine HudCsvFrameLine(const HudSnapshot& s) {
    HudCsvLine line;
    line.Int("demo_tick", s.tick);
    line.Int("paused", s.isPaused);
    line.Number("timescale", "%.3f", s.timeScale);
    line.Unsigned("steamid", s.steamId);
    line.Number("tick_fraction", "%.4f", s.tickFraction);
    line.Number("previous_speed", "%.3f", s.previousSpeed);
    line.Number("speed", "%.3f", s.velocity.speed);
    line.Number("drawn_speed", "%.3f", s.drawnSpeed);
    line.NumberIf("threshold", s.isWeaponKnown, "%.4f", s.threshold);
    line.Int("shows_threshold", s.isWeaponKnown && s.showsThreshold);
    line.Int("on_ground", s.isOnGround);
    line.Text("live_state", HudLiveStateName(s.liveState));
    line.Text("distance_text", s.distanceText);
    // The panel on the player's clock glides between its own ticks: their fraction and the speed it draws.
    const bool isFollowing = s.panelTick >= 0;
    line.Int("panel_tick", s.panelTick);
    line.NumberIf("panel_fraction", isFollowing, "%.4f", s.panelFraction);
    line.NumberIf("panel_previous_speed", isFollowing, "%.3f", s.panelPreviousSpeed);
    line.NumberIf("panel_speed", isFollowing, "%.3f", s.panelSpeed);
    line.NumberIf("panel_drawn_speed", isFollowing, "%.3f",
                  HudDrawnSpeed(s.panelPreviousSpeed, s.panelSpeed, s.panelFraction));
    return line;
}

HudCsvLine HudCsvUndrawnLine(int tick, uint64_t steamId, int keysTick, bool hasButtons, uint64_t buttons) {
    HudCsvLine line;
    line.Int("demo_tick", tick);
    line.Unsigned("steamid", steamId);
    line.Int("keys_tick", keysTick);
    line.Int("buttons_valid", hasButtons);
    line.Unsigned("buttons", buttons);
    return line;
}

HudCsvLine HudCsvShotLine(const HudShotRow& row) {
    HudCsvLine line;
    line.Int("demo_tick", row.tick);
    line.Unsigned("steamid", row.steamId);
    line.Int("round", row.round);
    line.Int("shots", row.shots);
    line.NumberIf("speed", row.speed >= 0.f, "%.4f", row.speed);
    line.Number("threshold", "%.4f", row.threshold);
    line.Int("on_ground", row.isOnGround);
    line.Text("verdict", row.verdict);
    line.Text("source", row.source);
    line.Text("record", row.record);
    line.NumberIf("last_shot_time", row.lastShotTime >= 0.f, "%.4f", row.lastShotTime);
    line.NumberIf("sim_time", row.simulationTime >= 0.f, "%.4f", row.simulationTime);
    line.Int("tick_read", row.isTickRead);
    line.Text("verdict_source", row.verdictSource);
    line.Text("cause", row.cause);
    line.Text("facts", row.facts);
    return line;
}

HudCsvLine HudCsvProbeLine(const HudProbeRow& row) {
    static const char* const kPosition[3] = {"x", "y", "z"};
    static const char* const kServer[3] = {"server_vx", "server_vy", "server_vz"};

    HudCsvLine line;
    line.Int("demo_tick", row.tick);
    line.Unsigned("steamid", row.steamId);
    line.Int("pawn", row.pawnIndex);
    Vector(line, kPosition, true, row.position);
    Vector(line, kServer, row.hasServerVelocity, row.serverVelocity);
    line.Int("interp_frame", row.interpolationFrame);
    line.Text("weapon_class", row.weaponClassName);
    line.Int("weapon_mode", row.weaponMode);
    line.Int("is_scoped", row.isScoped);
    line.NumberIf("sim_time", row.hasSimulationTime, "%.4f", row.simulationTime);
    line.Unsigned("buttons", row.buttons);
    line.Int("buttons_valid", row.hasButtons);
    return line;
}

HudCsvLine HudCsvDrawnLine(const HudDrawnRow& row) {
    static const char* const kStart[3] = {"start_x", "start_y", "start_z"};
    static const char* const kOrigin[3] = {"x", "y", "z"};
    static const char* const kAbs[3] = {"abs_x", "abs_y", "abs_z"};
    static const char* const kClient[3] = {"client_vx", "client_vy", "client_vz"};
    static const char* const kServer[3] = {"server_vx", "server_vy", "server_vz"};

    HudCsvLine line;
    line.Int("frame", row.frame);
    line.Int("demo_tick", row.tick);
    line.Int("paused", row.isPaused);
    line.Number("timescale", "%.3f", row.timeScale);
    line.Int("skipping", row.isSkipping);
    line.Unsigned("steamid", row.steamId);
    line.Int("pawn", row.pawnIndex);
    line.Int("alive", row.isAlive);
    line.Int("start_shown_tick", row.startShownTick);
    Vector(line, kStart, true, row.startPosition);
    line.NumberIf("start_sim_time", row.hasStartSimulationTime, "%.6f", row.startSimulationTime);
    line.Int("start_cmd_tick", row.startCommandTick);
    line.Int("net_updates", row.networkUpdates);
    line.Int("shown_tick", row.shownTick);
    Vector(line, kOrigin, row.hasNetworkOrigin, row.networkOrigin);
    Vector(line, kAbs, row.hasAbsOrigin, row.absOrigin);
    line.NumberIf("sim_time", row.hasSimulationTime, "%.6f", row.simulationTime);
    line.Int("cmd_tick", row.commandTick);
    line.IntIf("tick_base", row.hasTickBase, row.tickBase);
    Vector(line, kClient, row.hasClientVelocity, row.clientVelocity);
    Vector(line, kServer, row.hasServerVelocity, row.serverVelocity);
    return line;
}

// The graph's three kinds of row share one header: each fills its own columns and leaves the others empty. %.9g
// writes a float so it reads back bit for bit.
static HudCsvLine GraphLine(const HudCsvGraphDump& dump, const char* kind, int tick, float speed) {
    HudCsvLine line;
    line.Int("dump", dump.dump);
    line.Text("reason", dump.reason);
    line.Int("frame_tick", dump.frameTick);
    line.Unsigned("steamid", dump.steamId);
    line.Text("kind", kind);
    line.Int("tick", tick);
    line.Number("speed", "%.9g", speed);
    return line;
}

static void GraphEmpty(HudCsvLine& line, std::initializer_list<const char*> names) {
    for (const char* name : names) {
        line.Text(name, "");
    }
}

HudCsvLine HudCsvGraphSampleLine(const HudCsvGraphDump& dump, const HudHistorySample& sample) {
    HudCsvLine line = GraphLine(dump, "sample", sample.tick, sample.speed);
    line.Number("fraction", "%.9g", sample.fraction);
    line.Int("has_zone", sample.hasZone);
    line.Int("has_buttons", sample.hasButtons);
    line.Int("on_ground", sample.isOnGround);
    line.Unsigned("buttons", sample.buttons);
    line.Int("accuracy", (int)sample.accuracy);
    line.Int("drawn", sample.isDrawn);
    GraphEmpty(line, {"verdict", "threshold", "burst_shots", "accurate_before", "until_accurate", "tick_read"});
    line.Int("hit", sample.isHit);
    line.Text("by_hit", "");
    line.IntIf("hit_punch_ms", sample.hitPunchMs >= 0, sample.hitPunchMs);
    return line;
}

HudCsvLine HudCsvGraphMarkerLine(const HudCsvGraphDump& dump, const HudShotMarker& marker) {
    HudCsvLine line = GraphLine(dump, "marker", marker.tick, marker.speed);
    GraphEmpty(line, {"fraction", "has_zone", "has_buttons", "on_ground", "buttons", "accuracy", "drawn"});
    line.Text("verdict", HudShotVerdictName(marker.verdict));
    GraphEmpty(line, {"threshold", "burst_shots", "accurate_before", "until_accurate", "tick_read", "hit", "by_hit",
                      "hit_punch_ms"});
    return line;
}

HudCsvLine HudCsvGraphSummaryLine(const HudCsvGraphDump& dump, const HudShotSummary& summary) {
    HudCsvLine line = GraphLine(dump, "summary", summary.tick, summary.speed);
    GraphEmpty(line, {"fraction", "has_zone", "has_buttons", "on_ground", "buttons", "accuracy", "drawn"});
    line.Text("verdict", HudShotVerdictName(summary.verdict));
    line.Number("threshold", "%.9g", summary.threshold);
    line.Int("burst_shots", summary.burstShots);
    line.Int("accurate_before", summary.ticksAccurateBefore);
    line.Int("until_accurate", summary.ticksUntilAccurate);
    line.Int("tick_read", summary.isTickRead);
    line.Text("hit", "");
    line.Int("by_hit", summary.isStopFromHit);
    line.Text("hit_punch_ms", "");
    return line;
}
