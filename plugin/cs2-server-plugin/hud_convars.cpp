#include "hud_convars.h"

#include <array>
#include <cmath>
#include <nlohmann/json.hpp>
#include <utility>

#include "convars.h"
#include "hud_settings.h"
#include "icvar.h"
#include "log.h"

static void OnToggleChanged(CConVar<bool>* convar, CSplitScreenSlot slot, const bool* newValue, const bool* oldValue);

template <size_t... I>
static std::array<CConVar<bool>, sizeof...(I)> MakeToggleConvars(std::index_sequence<I...>) {
    return {
        {{kHudToggles[I].name, FCVAR_RELEASE, kHudToggles[I].help, kHudToggles[I].isOnByDefault, OnToggleChanged}...}};
}

static std::array<CConVar<bool>, kHudToggleCount> toggleConvars =
    MakeToggleConvars(std::make_index_sequence<kHudToggleCount>());

static void OnToggleChanged(CConVar<bool>* convar, CSplitScreenSlot slot, const bool* newValue, const bool* oldValue) {
    for (int i = 0; i < kHudToggleCount; i++) {
        if (convar == &toggleConvars[(size_t)i]) {
            HudSetOn((HudToggle)i, *newValue);
            Log("HUD setting %s %d", kHudToggles[i].name, *newValue ? 1 : 0);
        }
    }
}

static void OnHudGraphSecondsChanged(CConVar<float>* convar, CSplitScreenSlot slot, const float* newValue,
                                     const float* oldValue) {
    HudSetGraphSeconds(*newValue);
    Log("HUD graph %.2f s", HudGraphSeconds());
}

static CConVar<float> hud_graph_seconds(kHudGraphSecondsSetting, FCVAR_RELEASE,
                                        "How many seconds the HUD panel's speed graph shows, 2 to 10. Dragging the "
                                        "panel's left edge sets it.",
                                        kHudGraphMinSeconds, true, kHudGraphMinSeconds, true, kHudGraphMaxSeconds,
                                        OnHudGraphSecondsChanged);

static void OnHudStepsChanged(CConVar<int32>* convar, CSplitScreenSlot slot, const int32* newValue,
                              const int32* oldValue) {
    HudSetStepMode(*newValue == 1 ? HudStepMode::Kills : HudStepMode::BadShots);
    Log("HUD steps: %s", *newValue == 1 ? "kills" : "bad shots");
}

static CConVar<int32> hud_steps(kHudStepsSetting, FCVAR_RELEASE,
                                "What the HUD panel's step buttons go through: 0 the bad shots of the player on "
                                "screen, 1 every kill in the demo.",
                                0, true, 0, true, 1, OnHudStepsChanged);

// HudMirrorPanelPositions writing a convar: the panel's own place, not a new one.
static bool isMirroring = false;

// The default -1 -1 means docked. CS2 calls back with the default when it registers the convar, so the default can't be
// a real place: the panel would leave the main one before the settings are even read.
static void OnHudKeysPosChanged(CConVar<Vector2D>* convar, CSplitScreenSlot slot, const Vector2D* newValue,
                                const Vector2D* oldValue) {
    // The panel writing its own position back while it's dragged.
    if (isMirroring) {
        return;
    }

    HudSetKeysPanelPosition(newValue->x, newValue->y);
    if (newValue->x < 0.f || newValue->y < 0.f) {
        Log("HUD keys panel docked under the main panel");
    } else {
        Log("HUD keys panel moved to %.3f %.3f", newValue->x, newValue->y);
    }
}

static CConVar<Vector2D> hud_keys_pos(
    kHudKeysPositionSetting, FCVAR_RELEASE,
    "Position of the HUD keys panel as fractions of the screen size, \"x y\" from 0 0 "
    "(top left) to 1 1 (bottom right). -1 -1 (the default): docked under the main "
    "panel, following it.",
    Vector2D(-1.f, -1.f), true, Vector2D(-1.f, -1.f), true, Vector2D(1.f, 1.f), OnHudKeysPosChanged);

// As hud_keys_pos: -1 -1 is docked.
static void OnHudButtonsPosChanged(CConVar<Vector2D>* convar, CSplitScreenSlot slot, const Vector2D* newValue,
                                   const Vector2D* oldValue) {
    if (isMirroring) {
        return;
    }

    HudSetButtonsPanelPosition(newValue->x, newValue->y);
    if (newValue->x < 0.f || newValue->y < 0.f) {
        Log("HUD buttons panel docked on the main panel");
    } else {
        Log("HUD buttons panel moved to %.3f %.3f", newValue->x, newValue->y);
    }
}

static CConVar<Vector2D> hud_buttons_pos(
    kHudButtonsPositionSetting, FCVAR_RELEASE,
    "Position of the HUD buttons panel (replay 2 s, the steps) as fractions of the "
    "screen size, \"x y\" from 0 0 (top left) to 1 1 (bottom right). -1 -1 (the "
    "default): on top of the main panel, following it.",
    Vector2D(-1.f, -1.f), true, Vector2D(-1.f, -1.f), true, Vector2D(1.f, 1.f), OnHudButtonsPosChanged);

// As overlay_positions.cpp's MirrorPosition: a panel kept on screen ends up a rounding error away from the value asked
// for, which must not be written back forever.
static void MirrorPosition(CachedConVar& convar, float x, float y) {
    constexpr float kTolerance = 0.0001f;
    float convarX = 0.f;
    float convarY = 0.f;
    if (!ReadConVarVector2D(convar, &convarX, &convarY) ||
        (fabsf(convarX - x) < kTolerance && fabsf(convarY - y) < kTolerance)) {
        return;
    }
    isMirroring = true;
    WriteConVarVector2D(convar, x, y);
    isMirroring = false;
}

void HudMirrorPanelPositions() {
    static CachedConVar keysPosition = {kHudKeysPositionSetting};
    static CachedConVar buttonsPosition = {kHudButtonsPositionSetting};
    float x = 0.f;
    float y = 0.f;
    // Only once it has a place of its own: docked, the convar keeps its default.
    if (HudGetKeysPanelPosition(&x, &y)) {
        MirrorPosition(keysPosition, x, y);
    }
    // The buttons panel docks again when dropped back on the main panel: then the convar goes back to -1 -1.
    if (!HudGetButtonsPanelPosition(&x, &y)) {
        x = y = -1.f;
    }
    MirrorPosition(buttonsPosition, x, y);
}

static bool isPanelHiddenInSettings = false;

void HudWriteSettings(nlohmann::json* settings) {
    nlohmann::json& s = *settings;
    for (int i = 0; i < kHudToggleCount; i++) {
        s[kHudToggles[i].name] = HudIsOn((HudToggle)i);
    }
    s[kHudGraphSecondsSetting] = HudGraphSeconds();
    s[kHudStepsSetting] = (int)HudGetStepMode();
    // A docked panel isn't written: without its key, it stays docked.
    float x = 0.f;
    float y = 0.f;
    if (HudGetKeysPanelPosition(&x, &y)) {
        s[kHudKeysPositionSetting] = {x, y};
    }
    if (HudGetButtonsPanelPosition(&x, &y)) {
        s[kHudButtonsPositionSetting] = {x, y};
    }
}

static bool ReadPosition(const nlohmann::json& settings, const char* key, float* x, float* y) {
    auto it = settings.find(key);
    if (it == settings.end() || !it->is_array() || it->size() != 2 || !(*it)[0].is_number() || !(*it)[1].is_number()) {
        return false;
    }
    *x = (*it)[0].get<float>();
    *y = (*it)[1].get<float>();
    return true;
}

void HudReadSettings(const nlohmann::json& settings) {
    auto panel = settings.find("csdm_buttons_overlay");
    isPanelHiddenInSettings = panel != settings.end() && panel->is_boolean() && !panel->get<bool>();

    for (const HudToggleSetting& toggle : kHudToggles) {
        auto it = settings.find(toggle.name);
        if (it != settings.end() && it->is_boolean()) {
            CachedConVar convar = {toggle.name};
            WriteConVarBool(convar, it->get<bool>());
        }
    }
    auto seconds = settings.find(kHudGraphSecondsSetting);
    if (seconds != settings.end() && seconds->is_number()) {
        CachedConVar convar = {kHudGraphSecondsSetting};
        WriteConVarFloat(convar, seconds->get<float>());
    }
    auto steps = settings.find(kHudStepsSetting);
    if (steps != settings.end() && steps->is_number_integer()) {
        CachedConVar convar = {kHudStepsSetting};
        WriteConVarInt(convar, steps->get<int32_t>());
    }

    float x = 0.f;
    float y = 0.f;
    // Placed even when the saved place is the convar's value already, which wouldn't call back.
    if (ReadPosition(settings, kHudKeysPositionSetting, &x, &y)) {
        CachedConVar convar = {kHudKeysPositionSetting};
        WriteConVarVector2D(convar, x, y);
        HudSetKeysPanelPosition(x, y);
    }
    if (ReadPosition(settings, kHudButtonsPositionSetting, &x, &y)) {
        CachedConVar convar = {kHudButtonsPositionSetting};
        WriteConVarVector2D(convar, x, y);
        HudSetButtonsPanelPosition(x, y);
    }
}

bool HudIsPanelHiddenInSettings() { return isPanelHiddenInSettings; }
