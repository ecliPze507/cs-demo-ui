#include "hud_settings.h"

#include <atomic>

static constexpr uint32_t Bit(HudToggle toggle) { return 1u << (int)toggle; }

static constexpr uint32_t DefaultToggles() {
    uint32_t bits = 0;
    for (int i = 0; i < kHudToggleCount; i++) {
        bits |= kHudToggles[i].isOnByDefault ? Bit((HudToggle)i) : 0u;
    }
    return bits;
}

static std::atomic<uint32_t> toggles{DefaultToggles()};
static std::atomic<float> graphSeconds{kHudGraphMinSeconds};
static std::atomic<int> stepMode{(int)HudStepMode::BadShots};
static std::atomic<float> killerPovSeconds{kHudKillerPovDefaultSeconds};

bool HudIsOn(HudToggle toggle) { return (toggles & Bit(toggle)) != 0; }

void HudSetOn(HudToggle toggle, bool isOn) {
    if (isOn) {
        toggles |= Bit(toggle);
    } else {
        toggles &= ~Bit(toggle);
    }
}

std::string HudFlipCommand(HudToggle toggle) {
    return std::string(kHudToggles[(int)toggle].name) + (HudIsOn(toggle) ? " 0" : " 1");
}

float HudClampGraphSeconds(float seconds) {
    if (!(seconds >= kHudGraphMinSeconds)) {
        return kHudGraphMinSeconds;
    }
    return seconds > kHudGraphMaxSeconds ? kHudGraphMaxSeconds : seconds;
}

float HudGraphSeconds() { return graphSeconds; }

void HudSetGraphSeconds(float seconds) { graphSeconds = HudClampGraphSeconds(seconds); }

HudStepMode HudGetStepMode() { return (HudStepMode)stepMode.load(); }

void HudSetStepMode(HudStepMode mode) { stepMode = (int)mode; }

float HudKillerPovSeconds() { return killerPovSeconds; }

void HudSetKillerPovSeconds(float seconds) {
    killerPovSeconds = !(seconds >= kHudKillerPovMinSeconds) ? kHudKillerPovMinSeconds
                       : seconds > kHudKillerPovMaxSeconds   ? kHudKillerPovMaxSeconds
                                                             : seconds;
}

std::string HudStepsCommand(HudStepMode mode) {
    return std::string(kHudStepsSetting) + (mode == HudStepMode::Kills ? " 1" : " 0");
}
