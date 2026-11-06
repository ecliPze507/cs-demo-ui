#include "hud_panel_model.h"

#include <cstdio>
#include <cstring>

#include "hud_panel_frame.h"
#include "hud_ticks.h"
#include "hud_weapon.h"

float HudBarFraction(float speed, float maxSpeed) {
    if (!(maxSpeed > 0.f) || !(speed > 0.f)) {
        return 0.f;
    }

    float fraction = speed / maxSpeed;
    return fraction > 1.f ? 1.f : fraction;
}

HudSpeedZone HudZoneFor(float fraction) {
    // Colors only: whether a speed is accurate is HudSpeedAccuracyFor's, whose slack is in u/s (hud_weapon.h). The
    // panel picks the color by that state, not by the fraction.
    if (fraction <= kHudAccuracyThresholdFraction) {
        return HudSpeedZone::Accurate;
    }

    return fraction <= kHudFullInaccuracyFraction ? HudSpeedZone::Penalty : HudSpeedZone::Full;
}

// CS2's own HUD hues: the health green, an amber and the damage red. Amber is "moving, inaccurate" whatever the speed;
// red is full speed (and, from the panel, the air).
constexpr HudRgba kGreen = {163, 227, 91, 255};
constexpr HudRgba kAmber = {242, 179, 61, 255};
constexpr HudRgba kRed = {239, 75, 63, 255};

HudRgba HudZoneColor(float fraction) {
    return HudZoneFor(fraction) == HudSpeedZone::Accurate ? kGreen : HudInaccurateColor(fraction);
}

HudRgba HudInaccurateColor(float fraction) { return fraction > kHudFullInaccuracyFraction ? kRed : kAmber; }

HudLiveState HudLiveStateFor(bool hasPlayer, bool showsThreshold, int isOnGround, float speed, float threshold) {
    if (!hasPlayer) {
        return HudLiveState::NoPlayer;
    }
    if (!showsThreshold) {
        return HudLiveState::NoLimit;
    }
    if (isOnGround < 0) {
        return HudLiveState::Unknown;
    }
    if (isOnGround == 0) {
        return HudLiveState::InAir;
    }
    switch (HudSpeedAccuracyFor(speed, threshold)) {
        case HudSpeedAccuracy::Accurate:
            return HudLiveState::Accurate;
        case HudSpeedAccuracy::Borderline:
            return HudLiveState::Borderline;
        default:
            return HudLiveState::Moving;
    }
}

const char* HudLiveStateName(HudLiveState state) {
    switch (state) {
        case HudLiveState::NoPlayer:
            return "no_player";
        case HudLiveState::NoLimit:
            return "no_limit";
        case HudLiveState::InAir:
            return "in_air";
        case HudLiveState::Accurate:
            return "accurate";
        case HudLiveState::Moving:
            return "moving";
        case HudLiveState::Unknown:
            return "unknown";
        case HudLiveState::Borderline:
            return "borderline";
    }
    return "";
}

void HudFormatLimitDistance(HudLiveState state, float speed, float threshold, bool isLimitUnknown, char* out,
                            size_t size) {
    if (size == 0) {
        return;
    }
    switch (state) {
        case HudLiveState::NoLimit:
            snprintf(out, size, "no accuracy limit");
            return;
        case HudLiveState::InAir:
            snprintf(out, size, "no accuracy in the air");
            return;
        case HudLiveState::Unknown:
            snprintf(out, size, "%s", isLimitUnknown ? "scope unknown" : "ground state unknown");
            return;
        case HudLiveState::Accurate: {
            int under = HudShownUnits(threshold) - HudShownUnits(speed);
            if (under >= 1) {
                snprintf(out, size, "%d under limit", under);
            } else {
                snprintf(out, size, "just under limit");
            }
            return;
        }
        case HudLiveState::Borderline:
            snprintf(out, size, "may be inaccurate");
            return;
        case HudLiveState::Moving: {
            int over = HudShownUnits(speed) - HudShownUnits(threshold);
            if (over >= 1) {
                snprintf(out, size, "%d over limit", over);
            } else {
                snprintf(out, size, "just over limit");
            }
            return;
        }
        default:
            out[0] = '\0';
            return;
    }
}

struct DisplayName {
    const char* className;
    const char* name;
};

static const DisplayName displayNames[] = {
    {"weapon_ak47", "AK-47"},
    {"weapon_m4a1", "M4A4"},
    {"weapon_m4a1_silencer", "M4A1-S"},
    {"weapon_awp", "AWP"},
    {"weapon_ssg08", "SSG 08"},
    {"weapon_aug", "AUG"},
    {"weapon_sg556", "SG 553"},
    {"weapon_famas", "FAMAS"},
    {"weapon_galilar", "Galil AR"},
    {"weapon_scar20", "SCAR-20"},
    {"weapon_g3sg1", "G3SG1"},
    {"weapon_glock", "Glock-18"},
    {"weapon_usp_silencer", "USP-S"},
    {"weapon_hkp2000", "P2000"},
    {"weapon_p250", "P250"},
    {"weapon_fiveseven", "Five-SeveN"},
    {"weapon_tec9", "Tec-9"},
    {"weapon_cz75a", "CZ75-Auto"},
    {"weapon_elite", "Dual Berettas"},
    {"weapon_deagle", "Desert Eagle"},
    {"weapon_revolver", "R8 Revolver"},
    {"weapon_mac10", "MAC-10"},
    {"weapon_mp9", "MP9"},
    {"weapon_mp7", "MP7"},
    {"weapon_mp5sd", "MP5-SD"},
    {"weapon_ump45", "UMP-45"},
    {"weapon_p90", "P90"},
    {"weapon_bizon", "PP-Bizon"},
    {"weapon_nova", "Nova"},
    {"weapon_xm1014", "XM1014"},
    {"weapon_sawedoff", "Sawed-Off"},
    {"weapon_mag7", "MAG-7"},
    {"weapon_m249", "M249"},
    {"weapon_negev", "Negev"},
    {"weapon_taser", "Zeus x27"},
    {"weapon_hegrenade", "HE Grenade"},
    {"weapon_flashbang", "Flashbang"},
    {"weapon_smokegrenade", "Smoke"},
    {"weapon_molotov", "Molotov"},
    {"weapon_incgrenade", "Incendiary"},
    {"weapon_decoy", "Decoy"},
    {"weapon_c4", "C4"},
    {"weapon_healthshot", "Medi-Shot"},
};

const char* HudWeaponDisplayName(const char* className) {
    if (className == nullptr || className[0] == '\0') {
        return "";
    }

    for (const DisplayName& entry : displayNames) {
        if (strcmp(entry.className, className) == 0) {
            return entry.name;
        }
    }

    // Every knife skin has its own class (weapon_knife_karambit, weapon_bayonet...).
    if (strstr(className, "knife") != nullptr || strcmp(className, "weapon_bayonet") == 0) {
        return "Knife";
    }

    return strncmp(className, "weapon_", 7) == 0 ? className + 7 : className;
}

void HudSpeedHistory::Clear() {
    memset(isFilled_, 0, sizeof(isFilled_));
    newestTick_ = -1;
}

void HudSpeedHistory::Push(int tick, float speed, float fraction, bool hasZone, uint64_t buttons, bool hasButtons,
                           int isOnGround, HudSpeedAccuracy accuracy, bool isHit) {
    Store({tick, speed, fraction, hasZone, hasButtons, (int8_t)(isOnGround < 0 ? -1 : isOnGround > 0), buttons,
           accuracy, true, isHit});
}

void HudSpeedHistory::PushUndrawn(int tick, uint64_t buttons, bool hasButtons) {
    Store({tick, 0.f, 0.f, false, hasButtons, -1, buttons, HudSpeedAccuracy::Moving, false, false});
}

void HudSpeedHistory::Store(const HudHistorySample& sample) {
    int tick = sample.tick;
    if (tick < 0) {
        return;
    }

    if (newestTick_ >= 0 && (tick < newestTick_ || tick - newestTick_ > kHudMaxTickJump)) {
        Clear();
    }

    // Slots the ticks skipped since the newest sample would otherwise still hold samples kHudHistoryTicks older.
    if (newestTick_ >= 0) {
        for (int skipped = newestTick_ + 1; skipped < tick; skipped++) {
            isFilled_[skipped % kHudHistoryTicks] = false;
        }
    }

    int slot = tick % kHudHistoryTicks;
    // A tick drawn again keeps its first frame's sample. At 135 fps and up a tick gets 2 or 3 frames, and a later one
    // can already hold the next tick's keys and weapon (that tick's network update arrived), never its speed: kept,
    // the key lanes ran a tick early on 7% of ticks (docs/history.md). The first frame is the one hud-ticks.csv logs
    // and the validation checks.
    if (isFilled_[slot] && samples_[slot].tick == tick && samples_[slot].isDrawn && sample.isDrawn) {
        return;
    }
    samples_[slot] = sample;
    isFilled_[slot] = true;
    if (tick > newestTick_) {
        newestTick_ = tick;
    }
}

const HudHistorySample* HudSpeedHistory::At(int tick) const {
    if (tick < 0 || newestTick_ < 0 || tick > newestTick_ || newestTick_ - tick >= kHudHistoryTicks) {
        return nullptr;
    }

    int slot = tick % kHudHistoryTicks;
    return isFilled_[slot] && samples_[slot].tick == tick ? &samples_[slot] : nullptr;
}

float HudTickClock::Update(int tick, bool isPaused, float timeScale, double nowSeconds, float tickInterval) {
    double interval = HudTickIntervalOrDefault(tickInterval);
    double elapsed = hasTick_ ? nowSeconds - lastNow_ : 0.0;
    // A hitch (loading, alt-tab) isn't playback.
    if (elapsed < 0.0 || elapsed > 0.25) {
        elapsed = 0.0;
    }
    double demoSeconds = isPaused ? 0.0 : elapsed * timeScale;
    lastNow_ = nowSeconds;

    bool isSmoothing = timeScale > 0.f && timeScale <= kHudSmoothMaxTimeScale;
    if (!hasTick_ || tick != tick_) {
        bool isNextTick = hasTick_ && tick == tick_ + 1;
        // The count past the tick length carries over, but never more than this frame's time: the game changed tick
        // during this frame, so an excess beyond it means the clock ran ahead (after a seek, say), not that the tick
        // started earlier. A seek or a skipped tick starts on the tick.
        double carried = demoSecondsInTick_ + demoSeconds - interval;
        demoSecondsInTick_ = !isNextTick     ? interval
                             : carried > 0.0 ? (carried < demoSeconds ? carried : demoSeconds)
                                             : 0.0;
        hasTick_ = true;
        tick_ = tick;
    } else {
        demoSecondsInTick_ += demoSeconds;
    }

    // At full speed the clock stays at the tick, so slowing down mid-tick doesn't step back to the previous one.
    if (!isSmoothing) {
        demoSecondsInTick_ = interval;
    }
    float fraction = (float)(demoSecondsInTick_ / interval);
    fraction_ = !isSmoothing ? 1.f : fraction < 0.f ? 0.f : fraction > 1.f ? 1.f : fraction;
    return fraction_;
}

void HudShowReading(const HudPanelReading& reading, int* shownTick, HudPanelFrame* frame) {
    if (reading.tick != *shownTick) {
        bool isNextTick = *shownTick >= 0 && reading.tick == *shownTick + 1;
        frame->previousSpeed = isNextTick ? frame->speed : reading.speed;
        *shownTick = reading.tick;
    }
    frame->speed = reading.speed;
    frame->isSpeedNetworked = reading.isSpeedNetworked;
    frame->showsThreshold = reading.showsThreshold;
    frame->maxSpeed = reading.maxSpeed;
    frame->threshold = reading.threshold;
    frame->isScoped = reading.isScoped;
    snprintf(frame->weaponName, sizeof(frame->weaponName), "%s", HudWeaponDisplayName(reading.weaponClassName));
    frame->hasInputData = reading.hasButtons;
    frame->buttons = reading.buttons;
    frame->isOnGround = reading.isOnGround;
    frame->history.Push(reading.tick, reading.speed, HudBarFraction(reading.speed, reading.maxSpeed),
                        reading.showsThreshold, reading.buttons, reading.hasButtons, reading.isOnGround,
                        HudSpeedAccuracyFor(reading.speed, reading.threshold), reading.isHit);
}
