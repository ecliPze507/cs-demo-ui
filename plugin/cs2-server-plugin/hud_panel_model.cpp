#include "hud_panel_model.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "hud_panel_frame.h"
#include "hud_weapon.h"

HudRgba HudInaccurateColor(float fractionOfMaxSpeed) {
    return fractionOfMaxSpeed > kHudFullInaccuracyFraction ? kHudRed : kHudAmber;
}

HudLiveState HudLiveStateFor(bool hasPlayer, bool showsThreshold, int isOnGround, float speed, float threshold) {
    if (!hasPlayer) {
        return HudLiveState::NoPlayer;
    }
    if (!showsThreshold) {
        return HudLiveState::NoLimit;
    }
    return HudGroundStateFor(isOnGround, HudSpeedAccuracyFor(speed, threshold));
}

HudLiveState HudGroundStateFor(int isOnGround, HudSpeedAccuracy accuracy) {
    if (isOnGround < 0) {
        return HudLiveState::Unknown;
    }
    if (isOnGround == 0) {
        return HudLiveState::InAir;
    }
    switch (accuracy) {
        case HudSpeedAccuracy::Accurate:
            return HudLiveState::Accurate;
        case HudSpeedAccuracy::Borderline:
            return HudLiveState::Borderline;
        default:
            return HudLiveState::Moving;
    }
}

HudLiveState HudLiveStateOf(HudShotVerdict verdict) {
    switch (verdict) {
        case HudShotVerdict::Accurate:
            return HudLiveState::Accurate;
        case HudShotVerdict::Moving:
            return HudLiveState::Moving;
        case HudShotVerdict::Unknown:
            return HudLiveState::Unknown;
        case HudShotVerdict::Borderline:
            return HudLiveState::Borderline;
        case HudShotVerdict::Recovering:
            return HudLiveState::Recovering;
        default:
            return HudLiveState::InAir;
    }
}

static const HudStateLook looks[] = {
    {"", HudIcon::None, kHudInk, "no_player"},
    {"SPEED", HudIcon::None, kHudInk, "no_limit"},
    {"IN AIR", HudIcon::Up, kHudRed, "in_air"},
    {"ACCURATE", HudIcon::Check, kHudGreen, "accurate"},
    {"MOVING", HudIcon::Cross, kHudAmber, "moving"},
    {"UNKNOWN", HudIcon::Dash, kHudNeutralColor, "unknown"},
    {"AT LIMIT", HudIcon::Equal, kHudBorderlineColor, "borderline"},
    {"RECOVERING", HudIcon::Cross, kHudAmber, "recovering"},
};
static_assert(sizeof(looks) / sizeof(looks[0]) == (int)HudLiveState::Recovering + 1, "one look per HudLiveState");

const HudStateLook& HudLookOf(HudLiveState state) { return looks[(int)state]; }

HudRgba HudLiveColor(HudLiveState state, float fractionOfMaxSpeed) {
    return state == HudLiveState::Moving ? HudInaccurateColor(fractionOfMaxSpeed) : HudLookOf(state).color;
}

const char* HudLiveStateName(HudLiveState state) { return HudLookOf(state).name; }

static const char* StateNote(HudLiveState state, bool isLimitUnknown) {
    switch (state) {
        case HudLiveState::NoLimit:
            return "no accuracy limit";
        case HudLiveState::InAir:
            return "no accuracy in the air";
        case HudLiveState::Unknown:
            return isLimitUnknown ? "can't tell if scoped" : "can't tell if in the air";
        case HudLiveState::Borderline:
            return "may be inaccurate";
        default:
            return nullptr;
    }
}

void HudFormatLimitDistance(HudLiveState state, float speed, float threshold, bool isLimitUnknown, char* out,
                            size_t size) {
    if (size == 0) {
        return;
    }
    if (const char* note = StateNote(state, isLimitUnknown)) {
        snprintf(out, size, "%s", note);
        return;
    }
    switch (state) {
        case HudLiveState::Accurate: {
            int under = HudShownUnits(threshold) - HudShownUnits(speed);
            if (under >= 1) {
                snprintf(out, size, "%d under limit", under);
            } else {
                snprintf(out, size, "just under limit");
            }
            return;
        }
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

const char* HudShotNote(const HudBurst& shot) {
    if (shot.verdict == HudShotVerdict::Unknown && !shot.isTickRead) {
        return "too fast to judge: play slower";
    }
    bool isUndecided = shot.verdict == HudShotVerdict::Unknown || shot.verdict == HudShotVerdict::Borderline;
    return isUndecided ? StateNote(HudLiveStateOf(shot.verdict), shot.isLimitUnknown) : "\xE2\x80\x94";
}

bool HudFormatSlowed(float modifier, char* out, size_t size) {
    if (size == 0) {
        return false;
    }
    out[0] = '\0';
    if (!(modifier >= 0.f)) {
        return false;
    }
    int percent = (int)std::floor((double)modifier * 100.0 + 0.5);
    if (percent >= 100) {
        return false;
    }
    snprintf(out, size, "slowed to %d%%", percent);
    return true;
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

    if (strstr(className, "knife") != nullptr || strcmp(className, "weapon_bayonet") == 0) {
        return "Knife";
    }

    return strncmp(className, "weapon_", 7) == 0 ? className + 7 : className;
}

HudGraphLimit HudGraphLimitOf(const HudPanelFrame& frame, int shownTicks) {
    if (frame.showsThreshold) {
        return {frame.maxSpeed, frame.threshold, frame.hasPlayer};
    }
    if (!frame.hasPlayer || frame.isAlive) {
        return {};
    }
    for (int age = 0; age < shownTicks; age++) {
        const HudHistorySample* sample = frame.history.At(frame.history.NewestTick() - age);
        if (sample != nullptr && sample->isDrawn && sample->showsThreshold) {
            return {sample->maxSpeed, GetHudAccuracyThreshold(sample->maxSpeed), true};
        }
    }
    return {};
}

void HudShowReading(const HudPanelReading& reading, int* shownTick, HudPanelFrame* frame) {
    if (reading.tick != *shownTick) {
        bool isNextTick = *shownTick >= 0 && reading.tick == *shownTick + 1;
        frame->previousSpeed = isNextTick ? frame->speed : reading.speed;
        *shownTick = reading.tick;
    }
    frame->speed = reading.speed;
    frame->showsThreshold = reading.showsThreshold;
    frame->maxSpeed = reading.maxSpeed;
    frame->threshold = reading.threshold;
    frame->isScoped = reading.isScoped;
    snprintf(frame->weaponName, sizeof(frame->weaponName), "%s", HudWeaponDisplayName(reading.weaponClassName));
    frame->hasButtons = reading.hasButtons;
    frame->buttons = reading.buttons;
    frame->isOnGround = reading.isOnGround;
    frame->velocityModifier = reading.velocityModifier;
    frame->history.Push(reading.tick, reading.speed, reading.maxSpeed, reading.showsThreshold, reading.buttons,
                        reading.hasButtons, reading.isOnGround, HudSpeedAccuracyFor(reading.speed, reading.threshold),
                        reading.isHit, reading.hitPunchMs, reading.hitImpactBack);
}
