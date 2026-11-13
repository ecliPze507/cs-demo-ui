#pragma once

// The launcher and the plugin share these byte for byte; launcher/core/status.cpp reads the log lines.

inline constexpr char kHudEnvFollowPlayer[] = "HUD_FOLLOW_PLAYER";  // a SteamID64 (hud_follow.h)
inline constexpr char kHudEnvHistoryFile[] = "HUD_HISTORY_FILE";    // docs/history.md
inline constexpr char kHudEnvKillSheet[] = "HUD_KILL_SHEET";        // where the panel's menu writes the kill sheet
// Test runs: console commands run once a demo starts. Inherited from the launcher's own environment.
inline constexpr char kHudEnvDevExec[] = "HUD_DEV_EXEC";

// In %LOCALAPPDATA%.
inline constexpr char kHudDataFolder[] = "cs-demo-ui";

// Next to cs2.exe; the plugin starts it anew each time CS2 starts.
inline constexpr char kHudLogFile[] = "csdm.log";
// In game\csgo\cfg; written whenever a setting changes.
inline constexpr char kHudSettingsFile[] = "csdm_settings.json";

inline constexpr char kHudLogFirstFrame[] = "First hooked frame";
inline constexpr char kHudLogInactive[] = "plugin is inactive for this session";
inline constexpr char kHudLogSchemaMissing[] = "Schema: some fields are missing";
inline constexpr char kHudLogFieldsOff[] = "HUD fields: off: ";
inline constexpr char kHudLogBadShotsIndexed[] = "HUD: bad shots indexed";
inline constexpr char kHudLogKillsIndexed[] = "HUD: kills indexed: ";  // then "178 to step through"
// Then "<path> (177 kills)", or "<path> (177 kills; the demo's folder can't be written)".
inline constexpr char kHudLogKillSheetWritten[] = "HUD: kill sheet written: ";
inline constexpr char kHudLogKillSheetKept[] = "HUD: kill sheet already there, kept as it is: ";  // then the path
inline constexpr char kHudLogKillSheetFailed[] = "HUD: kill sheet not written: ";                 // then why
// Then "<SteamID64> (HUD_FOLLOW_PLAYER)" for the launcher's player, or "<SteamID64>" and kHudLogFollowIsIn or
// kHudLogFollowIsNotIn for any player.
inline constexpr char kHudLogFollowPlayer[] = "HUD: follow: player ";
inline constexpr char kHudLogFollowIsIn[] = " is in this demo";
inline constexpr char kHudLogFollowIsNotIn[] = "isn't in this demo";
// "HUD panel: 26.6 us average, ..." and "HUD update: 140.2 us average, ... frames, 0 unreadable probes".
inline constexpr char kHudLogPanelCost[] = "HUD panel: ";
inline constexpr char kHudLogUpdateCost[] = "HUD update: ";
inline constexpr char kHudLogAverage[] = " us average";
inline constexpr char kHudLogFrames[] = " frames, ";
inline constexpr char kHudLogProbes[] = " unreadable probes";

// The words after kHudLogFieldsOff, comma-separated (HudFormatFieldsLog).
inline constexpr char kHudFeatureWeapon[] = "weapon";
inline constexpr char kHudFeatureShots[] = "shots";
inline constexpr char kHudFeatureScope[] = "scope";
inline constexpr char kHudFeatureHits[] = "hits";
inline constexpr char kHudFeatureGround[] = "ground";
inline constexpr char kHudFeatureSpeed[] = "speed";
inline constexpr char kHudFeaturePlayers[] = "players";

// The settings the launcher's window shows, in this order.
inline constexpr const char* kHudShownSettings[] = {
    "csdm_buttons_overlay", "hud_graph_seconds", "hud_key_lanes",      "hud_keyboard",
    "hud_keys_pos",         "hud_buttons_pos",   "hud_steps",          "hud_kills_of_player",
    "hud_replay_buttons",   "hud_hit_marks",     "hud_punch",          "hud_shot_details",
    "hud_weapon_line",      "hud_speed_readout", "hud_limit_distance", "hud_tagged",
    "hud_time_axis",        "hud_shot_verdict",  "hud_punch_strip",    "hud_shot_info",
    "hud_all_ticks",        "hud_latency",       "csdm_overlay_scale", "csdm_overlay_background_opacity",
};
