#pragma once

#include <cstdint>
#include <string>

// The HUD's settings. Each has a convar (hud_convars.cpp) and is saved with CS Demo Manager's in csdm_settings.json,
// under the convar's name. The panel's menu (≡) and controls change them through their convars, so a change is
// logged and saved the same way from anywhere.

// The ones the menu switches on and off.
enum class HudToggle : uint8_t {
    KeysPanel,      // the keys held right now, in a panel of its own
    KeyLanes,       // the key lanes under the speed graph; the KEYS toggle left of the graph flips it too
    KillsOfPlayer,  // with the kill steps: only the player on screen's kills, not everyone's
    // The parts of the panel the menu can turn off (kill review, 6 Nov 2026: "some config toggle now that allows us to
    // activate/deactivate stuff so we don't get too crowded").
    ReplayButtons,  // back or forward 2, 5 or 10 s
    HitMarks,       // the hits on the graph
    Punch,          // a punched shot's "punched 1.4 deg, clean in 60 ms"
    ShotDetails,    // the shot row's "18 u/s · 1st of 2 · 0.1 s ago"
    // For Jeff's video (8 Nov 2026, "so that Jeff can focus on only what he needs"). A part turned off leaves no gap:
    // the panel closes up (HudPanelLayoutFor).
    WeaponLine,     // the top line's weapon and limit
    SpeedReadout,   // the state word and the speed
    LimitDistance,  // "62 under limit"
    Tagged,         // TAGGED and "slowed to 45%" while a hit slows the player
    TimeAxis,       // "-2 s ... now" under the graph
    ShotVerdict,    // the shot row's top line: "78 ms too early"
    PunchStrip,     // a punched shot's strip along the shot row's bottom
    // Jeff's change requests (8 Nov 2026, "they can take the whole screen for no reason"): the whole shot row, folded
    // away by default. The INFO toggle left of it flips it in one click; its parts keep their own switches.
    ShotInfo,
};
constexpr int kHudToggleCount = (int)HudToggle::ShotInfo + 1;

struct HudToggleSetting {
    const char* name;  // the convar
    bool isOnByDefault;
    const char* help;
    const char* label;        // its row in the panel's menu (kHudMenu, hud_panel_layout.h)
    const char* controlName;  // that row's control in the logs and in hud_preview's --active
    const char* previewFlag;  // hud_preview's "--flag on|off"
};
// By HudToggle.
inline constexpr HudToggleSetting kHudToggles[] = {
    {"hud_keyboard", true, "Draws the keys panel (the keys held right now), 0 to hide it, 1 to show it.", "Keys panel",
     "menu_keys_panel", "--keyboard"},
    {"hud_key_lanes", true, "Draws the key lanes under the HUD panel's speed graph, 0 to hide them, 1 to show them.",
     "Key lanes", "menu_key_lanes", "--lanes"},
    {"hud_kills_of_player", false,
     "With hud_steps 1: 1 steps through the kills of the player on screen only, 0 through everyone's.",
     "Only this player's kills", "menu_kills_of_player", "--kills-of-player"},
    {"hud_replay_buttons", true, "Draws the HUD panel's replay buttons (back or forward 2, 5 or 10 s), 0 to hide them.",
     "Replay buttons", "menu_replay_buttons", "--replay-buttons"},
    {"hud_hit_marks", true,
     "Marks hits on the HUD panel's graph (the pink drop, impact and aim punch time), 0 to hide them.",
     "Hit marks on the graph", "menu_hit_marks", "--hit-marks"},
    {"hud_punch", true, "Shows a punched shot's \"punched 1.4 deg, clean in 60 ms\" in the HUD panel, 0 to hide it.",
     "Punch line", "menu_punch", "--punch-line"},
    {"hud_shot_details", true,
     "Shows the shot row's details line (speed, burst, how long ago) in the HUD panel, 0 to hide it.",
     "Shot details line", "menu_shot_details", "--shot-details"},
    {"hud_weapon_line", true,
     "Shows the weapon and its limit at the top of the HUD panel, 0 to hide them. What a CS2 update left unreadable "
     "still shows.",
     "Weapon and limit", "menu_weapon_line", "--weapon-line"},
    {"hud_speed_readout", true, "Shows the HUD panel's state word (ACCURATE, MOVING) and speed, 0 to hide them.",
     "State and speed", "menu_speed_readout", "--speed-readout"},
    {"hud_limit_distance", true, "Shows how far the speed is from the limit (\"62 under limit\"), 0 to hide it.",
     "Distance to limit", "menu_limit_distance", "--limit-distance"},
    {"hud_tagged", true, "Shows TAGGED and \"slowed to 45%\" while a hit slows the player, 0 to hide them.",
     "TAGGED while slowed", "menu_tagged", "--tagged"},
    {"hud_time_axis", true, "Shows the time axis (\"-2 s ... now\") under the HUD panel's graph, 0 to hide it.",
     "Time axis", "menu_time_axis", "--time-axis"},
    {"hud_shot_verdict", true,
     "Shows the shot row's verdict line (\"78 ms too early\") in the HUD panel, 0 to hide it.", "Shot verdict line",
     "menu_shot_verdict", "--shot-verdict"},
    {"hud_punch_strip", true, "Shows a punched shot's strip along the bottom of the HUD panel, 0 to hide it.",
     "Punch strip", "menu_punch_strip", "--punch-strip"},
    {"hud_shot_info", false,
     "Shows the shot row under the HUD panel's graph (verdict, details, punch), 0 to fold it away. INFO left of it "
     "flips it too.",
     "Shot info", "menu_shot_info", "--shot-info"},
};
static_assert(sizeof(kHudToggles) / sizeof(kHudToggles[0]) == kHudToggleCount, "one entry per HudToggle");

bool HudIsOn(HudToggle toggle);
void HudSetOn(HudToggle toggle, bool isOn);
// The console command that flips it: "hud_punch 0" while it's on.
std::string HudFlipCommand(HudToggle toggle);

// The other settings' convars.
inline constexpr char kHudGraphSecondsSetting[] = "hud_graph_seconds";
inline constexpr char kHudStepsSetting[] = "hud_steps";
inline constexpr char kHudKeysPositionSetting[] = "hud_keys_pos";
inline constexpr char kHudButtonsPositionSetting[] = "hud_buttons_pos";

// The graph's time window. The default is the panel's original 2 seconds; the drag stops at the longest.
constexpr float kHudGraphMinSeconds = 2.f;
constexpr float kHudGraphMaxSeconds = 10.f;
// Not a number counts as the minimum.
float HudClampGraphSeconds(float seconds);

// How many seconds the speed graph shows (hud_graph_seconds), clamped. The minimum by default; dragging the panel's
// left edge sets it.
float HudGraphSeconds();
void HudSetGraphSeconds(float seconds);

// What the panel's ◁ ▷ step through (hud_steps): the bad shots of the player on screen (the default), or every kill
// in the demo (hud_kills.h).
enum class HudStepMode : int { BadShots = 0, Kills = 1 };
HudStepMode HudGetStepMode();
void HudSetStepMode(HudStepMode mode);
// "hud_steps 1" for the kills.
std::string HudStepsCommand(HudStepMode mode);

// Where the keys panel is (hud_keys_pos): its right middle point as fractions of the display size, like the main
// panel's csdm_buttons_overlay_pos. Until it's first dragged or the convar is set, it is docked under the main panel
// and follows it. Negative fractions dock it again (hud_keys_pos -1 -1, the default). False while docked. The state is
// in hud_overlay.cpp, with the dragging.
void HudSetKeysPanelPosition(float fractionX, float fractionY);
bool HudGetKeysPanelPosition(float* fractionX, float* fractionY);

// Where the buttons panel is (hud_buttons_pos): its row's right middle point as fractions of the display size. Until
// it's first dragged or the convar is set, it sits on top of the main panel and follows it; dropped back there, it
// docks again. Negative fractions dock it (the default). False while docked.
void HudSetButtonsPanelPosition(float fractionX, float fractionY);
bool HudGetButtonsPanelPosition(float* fractionX, float* fractionY);
