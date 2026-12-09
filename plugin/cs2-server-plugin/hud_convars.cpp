#include "hud_convars.h"

#include <array>
#include <cmath>
#include <nlohmann/json.hpp>
#include <utility>

#include "convars.h"
#include "hud_settings.h"
#include "icvar.h"
#include "log.h"

// One callback per convar: CS2 passes its own reference to the convar, not this CConVar.
template <size_t I>
static void OnToggleChanged(CConVar<bool>* convar, CSplitScreenSlot slot, const bool* newValue, const bool* oldValue) {
    HudSetOn((HudToggle)I, *newValue);
    Log("HUD setting %s %d", kHudToggles[I].name, *newValue ? 1 : 0);
}

template <size_t... I>
static std::array<CConVar<bool>, sizeof...(I)> MakeToggleConvars(std::index_sequence<I...>) {
    return {{{kHudToggles[I].name, FCVAR_RELEASE, kHudToggles[I].help, kHudToggles[I].isOnByDefault,
              OnToggleChanged<I>}...}};
}

static std::array<CConVar<bool>, kHudToggleCount> toggleConvars =
    MakeToggleConvars(std::make_index_sequence<kHudToggleCount>());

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
                                "screen in duels (rifle and Deagle, 2 s before a kill or death), 1 every kill in "
                                "the demo.",
                                0, true, 0, true, 1, OnHudStepsChanged);

static bool isMirroring = false;

// CS2 calls back with the default at registration, so the default, -1 -1, must mean docked.
struct PanelPlace {
    CachedConVar convar;
    const char* panel;
    const char* docked;
    void (*set)(float fractionX, float fractionY);
    bool (*get)(float* fractionX, float* fractionY);
    bool mirrorsDock;
    const char* help;
};

static PanelPlace places[] = {
    {{kHudKeysPositionSetting},
     "keys",
     "under",
     HudSetKeysPanelRightMiddle,
     HudGetKeysPanelRightMiddle,
     false,
     "Position of the HUD keys panel as fractions of the screen size, \"x y\" from 0 0 (top left) to 1 1 (bottom "
     "right). -1 -1 (the default): docked under the main panel, following it."},
    {{kHudButtonsPositionSetting},
     "buttons",
     "on",
     HudSetButtonsPanelRightMiddle,
     HudGetButtonsPanelRightMiddle,
     true,
     "Position of the HUD buttons panel (replay 2 s, the steps) as fractions of the screen size, \"x y\" from 0 0 "
     "(top left) to 1 1 (bottom right). -1 -1 (the default): on top of the main panel, following it."},
};
constexpr int kPlaceCount = (int)(sizeof(places) / sizeof(places[0]));

template <size_t I>
static void OnPlaceChanged(CConVar<Vector2D>* convar, CSplitScreenSlot slot, const Vector2D* newValue,
                           const Vector2D* oldValue) {
    if (isMirroring) {
        return;
    }
    places[I].set(newValue->x, newValue->y);
    if (newValue->x < 0.f || newValue->y < 0.f) {
        Log("HUD %s panel docked %s the main panel", places[I].panel, places[I].docked);
    } else {
        Log("HUD %s panel moved to %.3f %.3f", places[I].panel, newValue->x, newValue->y);
    }
}

template <size_t... I>
static std::array<CConVar<Vector2D>, sizeof...(I)> MakePlaceConvars(std::index_sequence<I...>) {
    return {{{places[I].convar.name, FCVAR_RELEASE, places[I].help, Vector2D(-1.f, -1.f), true, Vector2D(-1.f, -1.f),
              true, Vector2D(1.f, 1.f), OnPlaceChanged<I>}...}};
}

static std::array<CConVar<Vector2D>, kPlaceCount> placeConvars =
    MakePlaceConvars(std::make_index_sequence<kPlaceCount>());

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
    for (PanelPlace& place : places) {
        float x = -1.f;
        float y = -1.f;
        if (place.get(&x, &y) || place.mirrorsDock) {
            MirrorPosition(place.convar, x, y);
        }
    }
}

static bool isPanelHiddenInSettings = false;

void HudWriteSettings(nlohmann::json* settings) {
    nlohmann::json& s = *settings;
    for (int i = 0; i < kHudToggleCount; i++) {
        s[kHudToggles[i].name] = HudIsOn((HudToggle)i);
    }
    s[kHudGraphSecondsSetting] = HudGraphSeconds();
    s[kHudStepsSetting] = (int)HudGetStepMode();
    for (const PanelPlace& place : places) {
        float x = 0.f;
        float y = 0.f;
        if (place.get(&x, &y)) {
            s[place.convar.name] = {x, y};
        }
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

    for (PanelPlace& place : places) {
        float x = 0.f;
        float y = 0.f;
        if (ReadPosition(settings, place.convar.name, &x, &y)) {
            WriteConVarVector2D(place.convar, x, y);
        }
    }
}

bool HudIsPanelHiddenInSettings() { return isPanelHiddenInSettings; }
