#pragma once

#include <cstdint>
#include <string>

enum class HudToggle : uint8_t {
    KeysPanel,
    KeyLanes,
    KillsOfPlayer,
    ReplayButtons,
    HitMarks,
    PunchLine,
    ShotDetails,
    WeaponLine,
    SpeedReadout,
    LimitDistance,
    Tagged,
    TickNumbers,
    ShotVerdict,
    PunchStrip,
    ShotInfo,
    AllTicks,
    Latency,
    ControlPanel,
};
constexpr int kHudToggleCount = (int)HudToggle::ControlPanel + 1;

struct HudToggleSetting {
    const char* name;
    bool isOnByDefault;
    const char* help;
    const char* label;
    const char* controlName;
    const char* previewFlag;
};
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
     "Aim punch line", "menu_punch", "--punch-line"},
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
    {"hud_time_axis", true, "Shows the tick numbers under the HUD panel's graph, 0 to hide them.", "Tick numbers",
     "menu_time_axis", "--time-axis"},
    {"hud_shot_verdict", true,
     "Shows the shot row's verdict line (\"78 ms too early\") in the HUD panel, 0 to hide it.", "Shot timing line",
     "menu_shot_verdict", "--shot-verdict"},
    {"hud_punch_strip", true, "Shows a punched shot's strip along the bottom of the HUD panel, 0 to hide it.",
     "Aim punch strip", "menu_punch_strip", "--punch-strip"},
    {"hud_shot_info", false,
     "Shows the shot row under the HUD panel's graph (verdict, details, punch), 0 to fold it away. INFO left of it "
     "flips it too.",
     "Shot info", "menu_shot_info", "--shot-info"},
    {"hud_all_ticks", false, "Draws a line at every tick of the HUD panel's graph, 0 for the numbered ones only.",
     "Every tick on the graph", "menu_all_ticks", "--all-ticks"},
    {"hud_latency", false,
     "Shows the player's latency at the top left of the screen: how far ahead of the server their client ran, from "
     "their own commands. 0 to hide it.",
     "Latency", "menu_latency", "--latency"},
    {"hud_control_panel", false,
     "Pops the button strip out of the HUD panel into a control panel of its own (playback, speed, X-ray, killer "
     "POV), 0 to put it back.",
     "Control panel", "menu_control_panel", "--control-panel"},
};
static_assert(sizeof(kHudToggles) / sizeof(kHudToggles[0]) == kHudToggleCount, "one entry per HudToggle");

bool HudIsOn(HudToggle toggle);
void HudSetOn(HudToggle toggle, bool isOn);
std::string HudFlipCommand(HudToggle toggle);

inline constexpr char kHudGraphSecondsSetting[] = "hud_graph_seconds";
inline constexpr char kHudStepsSetting[] = "hud_steps";
inline constexpr char kHudKeysPositionSetting[] = "hud_keys_pos";
inline constexpr char kHudButtonsPositionSetting[] = "hud_buttons_pos";
inline constexpr char kHudControlPanelPositionSetting[] = "hud_control_pos";
inline constexpr char kHudKillerPovSecondsSetting[] = "hud_killer_pov_seconds";

constexpr float kHudKillerPovDefaultSeconds = 5.f;
constexpr float kHudKillerPovMinSeconds = 1.f;
constexpr float kHudKillerPovMaxSeconds = 30.f;
float HudKillerPovSeconds();
void HudSetKillerPovSeconds(float seconds);

constexpr float kHudGraphMinSeconds = 2.f;
constexpr float kHudGraphMaxSeconds = 10.f;
float HudClampGraphSeconds(float seconds);

float HudGraphSeconds();
void HudSetGraphSeconds(float seconds);

enum class HudStepMode : int { BadShots = 0, Kills = 1 };
HudStepMode HudGetStepMode();
void HudSetStepMode(HudStepMode mode);
std::string HudStepsCommand(HudStepMode mode);

void HudSetKeysPanelRightMiddle(float fractionX, float fractionY);
bool HudGetKeysPanelRightMiddle(float* fractionX, float* fractionY);

void HudSetButtonsPanelRightMiddle(float fractionX, float fractionY);
bool HudGetButtonsPanelRightMiddle(float* fractionX, float* fractionY);

void HudSetControlPanelRightMiddle(float fractionX, float fractionY);
bool HudGetControlPanelRightMiddle(float* fractionX, float* fractionY);
