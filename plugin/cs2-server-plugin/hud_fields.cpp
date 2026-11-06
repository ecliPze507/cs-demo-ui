#include "hud_fields.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "hud_contract.h"

HudFieldStatus HudFieldStatusFor(const HudFieldsFound& found) {
    HudFieldStatus status;
    status.hasWeapon = found.weaponServices && found.activeWeapon;
    status.hasShots = status.hasWeapon && found.clip;
    // Either one tells a scoped gun's limit (SelectHudWeaponModeIndex).
    status.hasScope = found.isScoped || (status.hasWeapon && found.weaponMode);
    status.hasHits = found.velocityModifier;
    status.hasGround = found.groundEntity;
    status.hasNetworkedSpeed = found.serverVelocity;
    return status;
}

static void Append(char* out, size_t size, const char* text) {
    size_t used = strlen(out);
    if (used + 1 >= size) {
        return;
    }
    snprintf(out + used, size - used, "%s%s", used > 0 ? "  \xC2\xB7  " : "", text);
}

void HudFormatFieldsOff(const HudFieldStatus& status, bool speedEstimated, char* out, size_t size) {
    if (size == 0) {
        return;
    }
    out[0] = '\0';
    const char* words[4];
    int count = 0;
    if (!status.hasWeapon) {
        words[count++] = kHudFeatureWeapon;
    } else if (!status.hasShots) {
        words[count++] = kHudFeatureShots;
    }
    if (!status.hasScope && status.hasWeapon) {
        words[count++] = kHudFeatureScope;
    }
    if (!status.hasHits) {
        words[count++] = kHudFeatureHits;
    }
    if (!status.hasGround) {
        words[count++] = kHudFeatureGround;
    }
    // One: "hits off". More: "off: shots, scope, hits", short enough for the room beside the panel's controls
    // (HudFitHeader; in game, 5 Nov 2026, "shots off · scope off · hits off" had to shrink to 70%).
    if (count == 1) {
        snprintf(out, size, "%s off", words[0]);
    } else if (count > 1) {
        snprintf(out, size, "off: %s", words[0]);
        for (int i = 1; i < count; i++) {
            size_t used = strlen(out);
            snprintf(out + used, size - used, ", %s", words[i]);
        }
    }
    if (speedEstimated) {
        Append(out, size, "speed estimated");
    }
}

void HudFormatFieldsLog(const HudFieldStatus& status, char* out, size_t size) {
    if (size == 0) {
        return;
    }
    if (status.IsComplete()) {
        snprintf(out, size, "all read");
        return;
    }
    snprintf(out, size, "off:");
    const struct {
        bool isOff;
        const char* word;
    } features[] = {
        {!status.hasWeapon, kHudFeatureWeapon}, {!status.hasShots, kHudFeatureShots},
        {!status.hasScope, kHudFeatureScope},   {!status.hasHits, kHudFeatureHits},
        {!status.hasGround, kHudFeatureGround}, {!status.hasNetworkedSpeed, kHudFeatureSpeed},
    };
    bool isFirst = true;
    for (const auto& feature : features) {
        if (!feature.isOff) {
            continue;
        }
        size_t used = strlen(out);
        snprintf(out + used, size - used, "%s %s", isFirst ? "" : ",", feature.word);
        isFirst = false;
    }
}

bool HudIsFieldHiddenIn(const char* list, const char* className, const char* fieldName) {
    if (list == nullptr || className == nullptr || fieldName == nullptr) {
        return false;
    }
    std::string qualified = std::string(className) + "::" + fieldName;
    const char* start = list;
    while (*start != '\0') {
        const char* end = strchr(start, ',');
        std::string item = end != nullptr ? std::string(start, (size_t)(end - start)) : std::string(start);
        // Spaces around the names don't count.
        size_t first = item.find_first_not_of(' ');
        size_t last = item.find_last_not_of(' ');
        item = first == std::string::npos ? "" : item.substr(first, last - first + 1);
        if (!item.empty() && (item == fieldName || item == qualified)) {
            return true;
        }
        if (end == nullptr) {
            break;
        }
        start = end + 1;
    }
    return false;
}

bool HudIsFieldHidden(const char* className, const char* fieldName) {
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4996)  // getenv: read here, not kept (the plugin's build allows it, the tests' doesn't)
#endif
    const char* list = getenv("HUD_DEV_HIDE_FIELD");
#ifdef _MSC_VER
#pragma warning(pop)
#endif
    return HudIsFieldHiddenIn(list, className, fieldName);
}
