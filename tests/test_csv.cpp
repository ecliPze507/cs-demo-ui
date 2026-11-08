#include <doctest/doctest.h>

#include <cstdio>
#include <string>

#include "hud_csv_rows.h"
#include "hud_shots.h"
#include "hud_speed_history.h"
#include "hud_state.h"

// The headers the tools read (tools/compare_*.py, docs/validation.md runs): a renamed or moved column breaks them.
static const char* const kTicksHeader =
    "demo_tick,paused,timescale,skipping,steamid,controller,pawn,alive,x,y,z,sim_time,interp_frame,"
    "server_vx,server_vy,server_vz,client_vx,client_vy,client_vz,abs_vx,abs_vy,abs_vz,"
    "speed_networked,speed_delta,speed,speed_source,networked_trusted,"
    "weapon_def,weapon_class,weapon_known,weapon_category,weapon_mode,is_scoped,mode_index,max_speed,threshold,"
    "shows_threshold,above_threshold,accuracy_penalty,velocity_modifier,buttons,network_position,buttons_valid,"
    "demo_predict,keys_tick,keys_tick_own,network_tick,on_ground,shots,shot_verdict,burst_tick,burst_verdict,timing_"
    "ticks,timing_text,"
    "live_state,distance_text,round,round_accurate,round_total,demo_accurate,demo_total,partial_round,warmup,"
    "shot_threshold,shot_ticks,is_hit,burst_by_hit,modifier_tick,shown_modifier,hit_punch_ms,shot_cause,shot_cause_ms,"
    "shot_punch_deg,"
    "shot_punched,shot_source,shot_punch_early_ms,shot_punch_gone_ms,shot_hits_enemy,"
    "player_tick,panel_tick,panel_speed,panel_buttons,panel_on_ground,panel_modifier,panel_burst_tick,"
    "panel_burst_verdict";
static const char* const kGraphHeader =
    "dump,reason,frame_tick,steamid,kind,tick,speed,fraction,has_zone,has_buttons,on_ground,buttons,accuracy,"
    "drawn,verdict,threshold,burst_shots,accurate_before,until_accurate,tick_read,hit,by_hit,hit_punch_ms";

TEST_CASE("csv: every row's names are its file's header, whatever it knows") {
    HudSnapshot s;
    CHECK(HudCsvTickLine(s, nullptr).Header() == kTicksHeader);
    s.hasShotAdded = true;
    CHECK(HudCsvTickLine(s, nullptr).Header() == kTicksHeader);
    s.shotAdded.hasPunch = true;
    s.shotAdded.hasPunchTimes = true;
    s.shotsTaken = 1;
    int64_t demoPredict = 2;
    CHECK(HudCsvTickLine(s, &demoPredict).Header() == kTicksHeader);

    CHECK(HudCsvFrameLine(s).Header() ==
          "demo_tick,paused,timescale,steamid,tick_fraction,previous_speed,speed,drawn_speed,threshold,"
          "shows_threshold,on_ground,live_state,distance_text,panel_tick,panel_fraction,panel_previous_speed,"
          "panel_speed,panel_drawn_speed");
    CHECK(HudCsvUndrawnLine(0, 0, 0, false, 0).Header() == "demo_tick,steamid,keys_tick,buttons_valid,buttons");
    CHECK(HudCsvShotLine(HudShotRow()).Header() ==
          "demo_tick,steamid,round,shots,speed,threshold,on_ground,verdict,source,record,last_shot_time,sim_time,"
          "tick_read,verdict_source,cause,facts");
    CHECK(HudCsvProbeLine(HudProbeRow()).Header() ==
          "demo_tick,steamid,pawn,x,y,z,server_vx,server_vy,server_vz,interp_frame,weapon_class,weapon_mode,"
          "is_scoped,sim_time,buttons,buttons_valid");

    HudCsvGraphDump dump;
    HudHistorySample sample = {};
    HudShotMarker marker = {};
    HudShotSummary summary;
    CHECK(HudCsvGraphSampleLine(dump, sample).Header() == kGraphHeader);
    CHECK(HudCsvGraphMarkerLine(dump, marker).Header() == kGraphHeader);
    CHECK(HudCsvGraphSummaryLine(dump, summary).Header() == kGraphHeader);
}

// A column of a line, by name.
static std::string Column(const HudCsvLine& line, const char* name) {
    std::string values = line.Values() + ",";
    size_t start = 0;
    for (const char* n : line.Names()) {
        size_t end = values.find(',', start);
        if (std::string(n) == name) {
            return values.substr(start, end - start);
        }
        start = end + 1;
    }
    return "?";
}

TEST_CASE("csv: a tick's shots are the ones the panel took, as the shot row judged them") {
    // Seen on this frame but held by the panel (a frame repeating its tick, or dropped after a jump, a switch of
    // player or an invalid frame): not in the row. The log used to keep them itself and judge them again by speed.
    HudSnapshot s;
    s.shots = 2;
    s.shotLimit.hasThreshold = true;
    s.shotLimit.threshold = 73.1f;
    s.velocity.speed = 200.f;
    s.isOnGround = 1;
    HudCsvLine none = HudCsvTickLine(s, nullptr);
    CHECK(Column(none, "shots") == "0");
    CHECK(Column(none, "shot_verdict") == "");
    // Taken: the shot row's verdict (here the record's, whatever the speed says).
    s.shotsTaken = 3;
    s.hasShotAdded = true;
    s.shotAdded.verdict = HudShotVerdict::Accurate;
    snprintf(s.shotList, sizeof(s.shotList), "%s", "100:accurate 100:accurate 100:accurate ");
    HudCsvLine taken = HudCsvTickLine(s, nullptr);
    CHECK(Column(taken, "shots") == "3");
    CHECK(Column(taken, "shot_verdict") == "accurate");
    CHECK(Column(taken, "shot_ticks") == "100:accurate 100:accurate 100:accurate ");
    CHECK(Column(taken, "shot_hits_enemy") == "");  // unknown: no history file
    s.shotAdded.hitsEnemy = 0;
    CHECK(Column(HudCsvTickLine(s, nullptr), "shot_hits_enemy") == "0");
    s.shotAdded.hitsEnemy = 1;
    CHECK(Column(HudCsvTickLine(s, nullptr), "shot_hits_enemy") == "1");
}

TEST_CASE("csv: an unknown value is an empty column") {
    HudProbeRow row;
    row.tick = 100;
    row.steamId = 76561198000000001ull;
    row.pawnIndex = 3;
    row.position[0] = 1.f;
    row.position[1] = -2.5f;
    row.position[2] = 0.0004f;
    row.weaponClassName = "weapon_ak47";
    row.weaponMode = 0;
    row.buttons = 9;
    row.hasButtons = true;
    CHECK(HudCsvProbeLine(row).Values() == "100,76561198000000001,3,1.000,-2.500,0.000,,,,-1,weapon_ak47,0,-1,,9,1");

    row.hasServerVelocity = true;
    row.serverVelocity[0] = 250.f;
    row.weaponClassName = nullptr;
    row.hasSimulationTime = true;
    row.simulationTime = 12.5f;
    CHECK(HudCsvProbeLine(row).Values() ==
          "100,76561198000000001,3,1.000,-2.500,0.000,250.000,0.000,0.000,-1,,0,-1,12.5000,9,1");
}

TEST_CASE("csv: the graph's rows fill their own columns") {
    HudCsvGraphDump dump;
    dump.dump = 2;
    dump.reason = "restore";
    dump.frameTick = 999;
    dump.steamId = 7;

    HudHistorySample sample = {};
    sample.tick = 990;
    sample.speed = 0.1f;
    sample.fraction = 0.5f;
    sample.hasZone = true;
    sample.isOnGround = -1;
    sample.buttons = 512;
    sample.accuracy = HudSpeedAccuracy::Moving;
    sample.isDrawn = true;
    sample.isHit = true;
    CHECK(HudCsvGraphSampleLine(dump, sample).Values() ==
          "2,restore,999,7,sample,990,0.100000001,0.5,1,0,-1,512,2,1,,,,,,,1,,");

    HudShotMarker marker = {991, 80.f, HudShotVerdict::Moving};
    CHECK(HudCsvGraphMarkerLine(dump, marker).Values() == "2,restore,999,7,marker,991,80,,,,,,,,moving,,,,,,,,");

    HudShotSummary summary;
    summary.tick = 991;
    summary.speed = 80.f;
    summary.verdict = HudShotVerdict::Moving;
    summary.threshold = 73.1f;
    summary.burstShots = 3;
    summary.ticksUntilAccurate = 4;
    summary.isStopFromHit = true;
    CHECK(HudCsvGraphSummaryLine(dump, summary).Values() ==
          "2,restore,999,7,summary,991,80,,,,,,,,moving,73.0999985,3,-1,4,1,,1,");
}
