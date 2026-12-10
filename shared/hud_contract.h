#pragma once

inline constexpr char kHudEnvFollowPlayer[] = "HUD_FOLLOW_PLAYER";
inline constexpr char kHudEnvHistoryFile[] = "HUD_HISTORY_FILE";
inline constexpr char kHudEnvKillSheet[] = "HUD_KILL_SHEET";
// The shot to land on once the demo plays: its tick in the history file.
inline constexpr char kHudEnvStartShot[] = "HUD_START_SHOT";
// A file the launcher rewrites to land on another shot while the game runs: "<tick> <SteamID64>".
inline constexpr char kHudEnvJumpFile[] = "HUD_JUMP_FILE";
inline constexpr char kHudEnvDevExec[] = "HUD_DEV_EXEC";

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
inline constexpr char kHudLogKillsIndexed[] = "HUD: kills indexed: ";
inline constexpr char kHudLogKillSheetWritten[] = "HUD: kill sheet written: ";
inline constexpr char kHudLogKillSheetKept[] = "HUD: kill sheet already there, kept as it is: ";
inline constexpr char kHudLogKillSheetFailed[] = "HUD: kill sheet not written: ";
inline constexpr char kHudLogFollowPlayer[] = "HUD: follow: player ";
inline constexpr char kHudLogFollowIsIn[] = " is in this demo";
inline constexpr char kHudLogFollowIsNotIn[] = "isn't in this demo";
inline constexpr char kHudLogPanelCost[] = "HUD panel: ";
inline constexpr char kHudLogUpdateCost[] = "HUD update: ";
inline constexpr char kHudLogAverage[] = " us average";
inline constexpr char kHudLogFrames[] = " frames, ";
inline constexpr char kHudLogProbes[] = " unreadable probes";

inline constexpr char kHudFeatureWeapon[] = "weapon";
inline constexpr char kHudFeatureShots[] = "shots";
inline constexpr char kHudFeatureScope[] = "scope";
inline constexpr char kHudFeatureHits[] = "hits";
inline constexpr char kHudFeatureGround[] = "ground";
inline constexpr char kHudFeatureSpeed[] = "speed";
inline constexpr char kHudFeaturePlayers[] = "players";
