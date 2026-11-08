#pragma once

// What hud-launcher and the plugin agree on, byte for byte: the names the launcher sets and the plugin reads, and the
// lines the plugin logs and the launcher's window reads (launcher/core/status.cpp). Nothing from plugin/.

// The plugin's environment, set by the launcher for cs2.exe.
inline constexpr char kHudEnvFollowPlayer[] = "HUD_FOLLOW_PLAYER";  // the SteamID64 the camera follows (hud_follow.h)
inline constexpr char kHudEnvHistoryFile[] = "HUD_HISTORY_FILE";    // the demo's history file (docs/history.md)
inline constexpr char kHudEnvKillSheet[] = "HUD_KILL_SHEET";        // where the panel's menu writes the kill sheet
// Test runs: console commands the plugin runs once when a demo starts, passed on from the launcher's own environment.
inline constexpr char kHudEnvDevExec[] = "HUD_DEV_EXEC";

// %LOCALAPPDATA%\cs-demo-ui: the history files, session journals, progress.csv, and kill sheets that can't go next to
// the demo.
inline constexpr char kHudDataFolder[] = "cs-demo-ui";

// In game\bin\win64, next to cs2.exe: the plugin's log, which it starts anew each time CS2 starts.
inline constexpr char kHudLogFile[] = "csdm.log";
// In game\csgo\cfg: the panel's settings, written whenever one changes.
inline constexpr char kHudSettingsFile[] = "csdm_settings.json";

// The plugin's log lines the launcher reads, or the part of them it looks for.
inline constexpr char kHudLogFirstFrame[] = "First hooked frame";
inline constexpr char kHudLogInactive[] = "plugin is inactive for this session";
inline constexpr char kHudLogSchemaMissing[] = "Schema: some fields are missing";
// "HUD fields: off: scope, hits", with the words below; "HUD fields: off: players" when it can't read the players.
inline constexpr char kHudLogFieldsOff[] = "HUD fields: off: ";
inline constexpr char kHudLogBadShotsIndexed[] = "HUD: bad shots indexed";
inline constexpr char kHudLogKillsIndexed[] = "HUD: kills indexed: ";  // then "178 to step through"
// Then "C:\demos\match.kills.xlsx (177 kills)", or "(177 kills; the demo's folder can't be written)" in the fallback.
inline constexpr char kHudLogKillSheetWritten[] = "HUD: kill sheet written: ";
inline constexpr char kHudLogKillSheetKept[] = "HUD: kill sheet already there, kept as it is: ";  // then the path
inline constexpr char kHudLogKillSheetFailed[] = "HUD: kill sheet not written: ";                 // then why
// "HUD: follow: player 76561198000000001 (HUD_FOLLOW_PLAYER)" names the player the launcher asked for; then lines about
// a player: "... is in this demo (slot 3)" or "... isn't in this demo; the camera is left as it is".
inline constexpr char kHudLogFollowPlayer[] = "HUD: follow: player ";
inline constexpr char kHudLogFollowIsIn[] = " is in this demo";
inline constexpr char kHudLogFollowIsNotIn[] = "isn't in this demo";
// The cost lines: "HUD panel: 26.6 us average, ..." and "HUD update: 140.2 us average, ... frames, 0 unreadable
// probes".
inline constexpr char kHudLogPanelCost[] = "HUD panel: ";
inline constexpr char kHudLogUpdateCost[] = "HUD update: ";
inline constexpr char kHudLogAverage[] = " us average";
inline constexpr char kHudLogFrames[] = " frames, ";
inline constexpr char kHudLogProbes[] = " unreadable probes";

// The features "HUD fields: off: " lists (HudFormatFieldsLog), and "players".
inline constexpr char kHudFeatureWeapon[] = "weapon";
inline constexpr char kHudFeatureShots[] = "shots";
inline constexpr char kHudFeatureScope[] = "scope";
inline constexpr char kHudFeatureHits[] = "hits";
inline constexpr char kHudFeatureGround[] = "ground";
inline constexpr char kHudFeatureSpeed[] = "speed";
inline constexpr char kHudFeaturePlayers[] = "players";

// The settings in csdm_settings.json the launcher's window shows, in this order: the panel's visibility, the HUD's own,
// the overlay's scale and opacity.
inline constexpr const char* kHudShownSettings[] = {
    "csdm_buttons_overlay",
    "hud_graph_seconds",
    "hud_key_lanes",
    "hud_keyboard",
    "hud_keys_pos",
    "hud_buttons_pos",
    "hud_steps",
    "hud_kills_of_player",
    "hud_replay_buttons",
    "hud_hit_marks",
    "hud_punch",
    "hud_shot_details",
    "hud_weapon_line",
    "hud_speed_readout",
    "hud_limit_distance",
    "hud_tagged",
    "hud_time_axis",
    "hud_shot_verdict",
    "hud_punch_strip",
    "hud_shot_info",
    "csdm_overlay_scale",
    "csdm_overlay_background_opacity",
};
