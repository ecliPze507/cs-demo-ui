// Kill review (6 Nov 2026): the kill steps (hud_kills.h), the kill sheet's file (shared/kill_sheet.h, xlsx.h), the
// panel's menu, and the buttons panel with the kill line (hud_panel_layout.h).
#include <doctest/doctest.h>

#include <cstring>
#include <string>
#include <vector>

#include "hud_kill_sheet.h"
#include "hud_kills.h"
#include "hud_panel_layout.h"
#include "kill_sheet.h"
#include "win.h"
#include "xlsx.h"

namespace {

constexpr float kTick = 1.f / 64.f;

HudFileKill Kill(int tick, int killer, int victim, uint16_t flags = kHudKillInMatch, uint16_t itemDef = 7) {
    HudFileKill kill;
    kill.tick = tick;
    kill.killer = killer;
    kill.victim = victim;
    kill.flags = flags;
    kill.itemDef = itemDef;
    kill.weapon = itemDef == 7 ? "AK-47" : "";
    return kill;
}

uint32_t U32(const std::string& bytes, size_t at) {
    return (uint32_t)(uint8_t)bytes[at] | (uint32_t)(uint8_t)bytes[at + 1] << 8 |
           (uint32_t)(uint8_t)bytes[at + 2] << 16 | (uint32_t)(uint8_t)bytes[at + 3] << 24;
}

uint16_t U16(const std::string& bytes, size_t at) {
    return (uint16_t)((uint8_t)bytes[at] | (uint8_t)bytes[at + 1] << 8);
}

}  // namespace

TEST_CASE("kill steps: the fight is the killer's shots up to the kill, no gap over 2 s, none over 10 s back") {
    // A spray, a pause of 1.5 s, a tap, then the kill shot.
    std::vector<int> shots = {1000, 1006, 1012, 1108, 1200};
    CHECK(HudFightStartTick(shots, 1200, kTick) == 1000);
    // A gap of more than 2 s (128 ticks) ends it: the shots before don't belong to this fight.
    shots = {800, 1000, 1100, 1200};
    CHECK(HudFightStartTick(shots, 1200, kTick) == 1000);
    shots = {1000, 1129, 1200};
    CHECK(HudFightStartTick(shots, 1200, kTick) == 1129);
    // Never more than 10 s (640 ticks) before the kill.
    shots.clear();
    for (int tick = 0; tick <= 1200; tick += 100) {
        shots.push_back(tick);
    }
    CHECK(HudFightStartTick(shots, 1200, kTick) == 600);
    // The last shot must be within 1 s of the kill, else the kill wasn't the fight's (a grenade, the knife).
    shots = {1000, 1100};
    CHECK(HudFightStartTick(shots, 1200, kTick) == -1);
    shots = {1100, 1136};
    CHECK(HudFightStartTick(shots, 1200, kTick) == 1100);
    // Shots after the kill don't count; none at all: no fight.
    shots = {1300};
    CHECK(HudFightStartTick(shots, 1200, kTick) == -1);
    CHECK(HudFightStartTick({}, 1200, kTick) == -1);
    // Two shots on one tick (a shotgun's records, a Glock burst).
    shots = {1190, 1190, 1200};
    CHECK(HudFightStartTick(shots, 1200, kTick) == 1190);
}

TEST_CASE("kill steps: a jump plays from 2 s before the fight, pauses 1 s after the kill") {
    HudLanding landing = HudKillLandingFor(1000, 1200, kTick);
    CHECK(landing.seekTick == 1000 - 128);
    CHECK(landing.pauseTick == 1200 + 64);
    // No fight: 3 s before the kill.
    landing = HudKillLandingFor(-1, 1200, kTick);
    CHECK(landing.seekTick == 1200 - 192);
    // Never before the demo's start.
    CHECK(HudKillLandingFor(50, 100, kTick).seekTick == 0);
    // At another tick rate, the same seconds.
    landing = HudKillLandingFor(1000, 1200, 1.f / 128.f);
    CHECK(landing.seekTick == 1000 - 256);
    CHECK(landing.pauseTick == 1200 + 128);
}

TEST_CASE("kill steps: the match's kills by a player, not warmup, the world or one's own death") {
    CHECK(HudIsReviewedKill(Kill(100, 0, 1)));
    CHECK_FALSE(HudIsReviewedKill(Kill(100, 0, 1, 0)));  // warmup
    CHECK_FALSE(HudIsReviewedKill(Kill(100, -1, 1)));    // the world: a fall, the bomb
    CHECK_FALSE(HudIsReviewedKill(Kill(100, 1, 1)));     // own grenade
    CHECK(HudIsReviewedKill(Kill(100, 0, 1, kHudKillInMatch | kHudKillTeamKill)));

    CHECK(HudIsGunKill(Kill(100, 0, 1)));
    HudFileKill grenade = Kill(100, 0, 1, kHudKillInMatch, 0);
    grenade.weapon = "HE Grenade";
    CHECK_FALSE(HudIsGunKill(grenade));
    grenade.weapon = "Molotov";
    CHECK_FALSE(HudIsGunKill(grenade));
    grenade.weapon = "Knife";
    CHECK_FALSE(HudIsGunKill(grenade));
    grenade.weapon = "";
    CHECK_FALSE(HudIsGunKill(grenade));
    // The item decides when it's known: 42 is the CT knife.
    CHECK_FALSE(HudIsGunKill(Kill(100, 0, 1, kHudKillInMatch, 42)));
    HudFileKill noItem = Kill(100, 0, 1, kHudKillInMatch, 0);
    noItem.weapon = "AWP";
    CHECK(HudIsGunKill(noItem));
}

TEST_CASE("kill steps: ◁ ▷ by position, from the kill landed on, else from the tick on screen") {
    // Two kills on one tick (a double kill) are two steps.
    std::vector<int> ticks = {1000, 2000, 2000, 3000};
    CHECK(HudNextKill(ticks, 500, -1) == 0);
    CHECK(HudNextKill(ticks, 1000, -1) == 1);
    CHECK(HudNextKill(ticks, 2500, -1) == 3);
    CHECK(HudNextKill(ticks, 3000, -1) == -1);
    CHECK(HudPreviousKill(ticks, 500, -1) == -1);
    CHECK(HudPreviousKill(ticks, 2000, -1) == 2);
    CHECK(HudPreviousKill(ticks, 2999, -1) == 2);
    // Landed on the first of the double kill: ▷ goes to the second, though it's on the same tick.
    CHECK(HudNextKill(ticks, 1900, 1) == 2);
    CHECK(HudPreviousKill(ticks, 1900, 1) == 0);
    CHECK(HudNextKill(ticks, 2950, 3) == -1);
    CHECK(HudPreviousKill(ticks, 900, 0) == -1);
    // The counter.
    CHECK(HudKillPosition(ticks, 1900, 1) == 2);
    CHECK(HudKillPosition(ticks, 500, -1) == 0);
    CHECK(HudKillPosition(ticks, 2000, -1) == 3);
    // The landed kill stays the counter's around its landing.
    HudLanding landing = {872, 1264};
    CHECK(HudKeepsLandedKill(landing, 872 - 64, false));
    CHECK_FALSE(HudKeepsLandedKill(landing, 872 - 65, false));
    CHECK(HudKeepsLandedKill(landing, 1264 + 192, false));
    CHECK_FALSE(HudKeepsLandedKill(landing, 1264 + 193, false));
    CHECK(HudKeepsLandedKill(landing, 99999, true));
}

TEST_CASE("kill line: CS2's clock, the weapon's name and what sets the kill apart") {
    HudFileKill kill = Kill(100, 0, 1, kHudKillInMatch | kHudKillHeadshot | kHudKillWallbang);
    kill.round = 7;
    kill.roundSeconds = 17.9f;
    kill.roundTimeSeconds = 115.f;
    char clock[16];
    HudFormatRoundClock(kill, clock, sizeof(clock));
    CHECK(std::string(clock) == "1:38");  // 97.1 s left shows as 1:38
    kill.roundSeconds = 0.f;
    HudFormatRoundClock(kill, clock, sizeof(clock));
    CHECK(std::string(clock) == "1:55");
    kill.roundSeconds = 120.f;
    HudFormatRoundClock(kill, clock, sizeof(clock));
    CHECK(std::string(clock) == "0:00");
    kill.roundSeconds = -1.f;
    HudFormatRoundClock(kill, clock, sizeof(clock));
    CHECK(std::string(clock).empty());
    kill.flags |= kHudKillAfterPlant;
    HudFormatRoundClock(kill, clock, sizeof(clock));
    CHECK(std::string(clock) == "bomb");

    CHECK(HudKillNotes(kill) == "HS \xC2\xB7 wallbang");
    CHECK(HudKillNotes(Kill(100, 0, 1)).empty());
    HudFileKill m4 = Kill(100, 0, 1);
    m4.weapon = "M4A1";
    CHECK(HudKillWeaponName(m4) == "M4A1-S");
    m4.weapon = "M4A4";
    CHECK(HudKillWeaponName(m4) == "M4A4");

    char left[24], right[64];
    kill.flags = kHudKillInMatch | kHudKillHeadshot;
    kill.roundSeconds = 17.9f;
    HudFormatKillLine(kill, left, sizeof(left), right, sizeof(right));
    CHECK(std::string(left) == "R7 1:38");
    CHECK(std::string(right) == "AK-47 \xC2\xB7 HS");
}

TEST_CASE("kill sheet: the verdict's word, the panel's in lower case") {
    CHECK(HudKillSheetWord(HudShotVerdict::Accurate) == "accurate");
    CHECK(HudKillSheetWord(HudShotVerdict::Moving) == "moving");
    CHECK(HudKillSheetWord(HudShotVerdict::InAir) == "in air");
    CHECK(HudKillSheetWord(HudShotVerdict::Recovering) == "recovering");
    CHECK(HudKillSheetWord(HudShotVerdict::Borderline) == "at limit");
    CHECK(HudKillSheetWord(HudShotVerdict::Unknown) == "unknown");
}

TEST_CASE("xlsx: column names, escaping and the zip's CRC") {
    CHECK(XlsxColumnName(0) == "A");
    CHECK(XlsxColumnName(25) == "Z");
    CHECK(XlsxColumnName(26) == "AA");
    CHECK(XlsxColumnName(15) == "P");
    CHECK(XlsxEscape("a<b & \"c\">") == "a&lt;b &amp; &quot;c&quot;&gt;");
    CHECK(XlsxEscape(std::string("x\x01y\tz", 5)) == "xy\tz");
    CHECK(XlsxEscape("s1mple \xC2\xB7 \xE2\x96\xB8") == "s1mple \xC2\xB7 \xE2\x96\xB8");
    // The zlib CRC-32 of "123456789".
    CHECK(XlsxCrc32("123456789") == 0xCBF43926u);
    CHECK(XlsxCrc32("") == 0u);
}

TEST_CASE("xlsx: a stored zip with a central directory a reader finds every part in") {
    std::string zip = XlsxZip({{"a.xml", "<a/>"}, {"dir/b.xml", "hello"}});
    CHECK(U32(zip, 0) == 0x04034B50u);
    CHECK(U16(zip, 8) == 0);  // stored
    CHECK(U32(zip, 14) == XlsxCrc32("<a/>"));
    CHECK(U32(zip, 18) == 4);
    CHECK(zip.substr(30, 5) == "a.xml");
    // The end record names the directory.
    size_t end = zip.size() - 22;
    CHECK(U32(zip, end) == 0x06054B50u);
    CHECK(U16(zip, end + 10) == 2);
    uint32_t directory = U32(zip, end + 16);
    CHECK(U32(zip, directory) == 0x02014B50u);
    CHECK(U32(zip, directory + 42) == 0);  // the first entry's offset
    // The second entry's offset points at its local header.
    size_t second = directory + 46 + 5;
    CHECK(U32(zip, second) == 0x02014B50u);
    CHECK(U32(zip, U32(zip, second + 42)) == 0x04034B50u);
    CHECK(zip.substr(second + 46, 9) == "dir/b.xml");
}

TEST_CASE("xlsx: the sheet's XML: bold frozen header, filter, inline text, numbers and the answer list") {
    XlsxSheet sheet;
    sheet.name = "Kills";
    sheet.header = {"#", "Killer", "Your call"};
    sheet.widths = {5, 18, 12};
    sheet.rows = {{XlsxNumber(1), XlsxText("b1t & co"), XlsxText("")}, {XlsxNumber(2.5), XlsxText(" x")}};
    sheet.listColumn = 2;
    sheet.listValues = {"accurate", "inaccurate", "unsure"};
    std::vector<XlsxEntry> parts = XlsxParts(sheet);
    std::string xml;
    std::string workbook;
    for (const XlsxEntry& part : parts) {
        if (part.name == "xl/worksheets/sheet1.xml") {
            xml = part.data;
        }
        if (part.name == "xl/workbook.xml") {
            workbook = part.data;
        }
    }
    REQUIRE(!xml.empty());
    CHECK(xml.find("<c r=\"A1\" s=\"1\" t=\"inlineStr\"><is><t>#</t></is></c>") != std::string::npos);
    CHECK(xml.find("state=\"frozen\"") != std::string::npos);
    CHECK(xml.find("<c r=\"A2\"><v>1</v></c>") != std::string::npos);
    CHECK(xml.find("<c r=\"A3\"><v>2.5</v></c>") != std::string::npos);
    CHECK(xml.find("<t>b1t &amp; co</t>") != std::string::npos);
    CHECK(xml.find("<t xml:space=\"preserve\"> x</t>") != std::string::npos);
    CHECK(xml.find("C2\"") == std::string::npos);  // an empty cell isn't written
    CHECK(xml.find("<autoFilter ref=\"A1:C3\"/>") != std::string::npos);
    CHECK(xml.find("sqref=\"C2:C1048576\"><formula1>\"accurate,inaccurate,unsure\"</formula1>") != std::string::npos);
    CHECK(xml.find("<col min=\"2\" max=\"2\" width=\"18\" customWidth=\"1\"/>") != std::string::npos);
    CHECK(workbook.find("<sheet name=\"Kills\"") != std::string::npos);
    CHECK(workbook.find("'Kills'!$A$1:$C$3") != std::string::npos);
    // Schema order: sheetData, autoFilter, dataValidations.
    CHECK(xml.find("</sheetData>") < xml.find("<autoFilter"));
    CHECK(xml.find("<autoFilter") < xml.find("<dataValidations"));
}

TEST_CASE("kill sheet: next to the demo, named after it") {
    CHECK(KillSheetPathFor(L"C:\\demos\\faceit3.dem") == L"C:\\demos\\faceit3.kills.xlsx");
    CHECK(KillSheetPathFor(L"C:\\demos.v2\\match") == L"C:\\demos.v2\\match.kills.xlsx");
    CHECK(KillSheetPathFor(L"match.dem") == L"match.kills.xlsx");
}

TEST_CASE("panel menu: ≡ at the top right, its rows under it, the top line ending left of it") {
    HudPanelOptions options;
    HudPanelGeometry closed = HudPanelLayoutFor(options);
    CHECK(closed.menuToggle.x1 == closed.right);
    CHECK(closed.headerRight < closed.menuToggle.x0);
    CHECK(closed.menu.IsEmpty());
    float y = (closed.menuToggle.y0 + closed.menuToggle.y1) * 0.5f;
    CHECK(HudControlAt(closed, closed.menuToggle.x0 + 1.f, y) == HudControl::MenuToggle);

    options.isMenuOpen = true;
    HudPanelGeometry open = HudPanelLayoutFor(options);
    REQUIRE_FALSE(open.menu.IsEmpty());
    CHECK(open.menu.x1 == open.right);
    CHECK(open.menu.y0 > open.menuToggle.y1);
    // Taller than a short panel, it stays on the display: up from the display's bottom, its top on the display.
    HudPanelOptions limited = options;
    limited.menuTopLimit = -500.f;
    limited.menuBottomLimit = open.menu.y1 - 40.f;
    HudPanelGeometry raised = HudPanelLayoutFor(limited);
    CHECK(raised.menu.y1 == doctest::Approx(limited.menuBottomLimit));
    CHECK(raised.menu.y1 - raised.menu.y0 == doctest::Approx(open.menu.y1 - open.menu.y0));
    CHECK(raised.menuRows[kHudMenuRows - 1].y1 <= raised.menu.y1);
    limited.menuTopLimit = 10.f;
    limited.menuBottomLimit = 100.f;
    CHECK(HudPanelLayoutFor(limited).menu.y0 == doctest::Approx(10.f));
    // Room enough: under the ≡, whatever the limits.
    limited.menuTopLimit = -500.f;
    limited.menuBottomLimit = 2000.f;
    CHECK(HudPanelLayoutFor(limited).menu.y0 == open.menu.y0);
    // Kept where it opened while the panel changes height round it, still on the display.
    limited.hasMenuTop = true;
    limited.menuTop = 47.f;
    limited.showsSpeed = false;
    CHECK(HudPanelLayoutFor(limited).menu.y0 == doctest::Approx(47.f));
    limited.menuTop = -800.f;
    CHECK(HudPanelLayoutFor(limited).menu.y0 == doctest::Approx(-500.f));
    // Each row is its setting; the first holds the two step choices; the rest of the box takes the click.
    for (int i = 1; i < kHudMenuRows; i++) {
        const HudRect& row = open.menuRows[i];
        CHECK(HudControlAt(open, (row.x0 + row.x1) * 0.5f, (row.y0 + row.y1) * 0.5f) == kHudMenu[i]);
    }
    const HudRect& first = open.menuRows[0];
    float firstY = (first.y0 + first.y1) * 0.5f;
    CHECK(HudControlAt(open, (open.menuStepKills.x0 + open.menuStepKills.x1) * 0.5f, firstY) ==
          HudControl::MenuStepKills);
    CHECK(HudControlAt(open, (open.menuStepBadShots.x0 + open.menuStepBadShots.x1) * 0.5f, firstY) ==
          HudControl::MenuStepBadShots);
    CHECK(HudControlAt(open, first.x0 + 2.f, firstY) == HudControl::MenuArea);
    // The open menu covers the graph's shots and controls under it.
    CHECK(HudControlAt(open, open.menu.x0 + 2.f, open.menu.y1 - 2.f) == HudControl::MenuArea);
}

// From the panel's right edge, which is where the panel is placed.
float FromRight(const HudButtonsPanelGeometry& g, float x) { return g.width - x; }

TEST_CASE(
    "buttons panel: the buttons at its right; without the replay buttons it's narrower; kills widen the counter") {
    HudButtonsPanelOptions options;
    HudButtonsPanelGeometry with = HudButtonsPanelLayoutFor(options);
    REQUIRE(with.width > 0.f);
    CHECK(with.killLine.IsEmpty());
    CHECK(with.killLineHeight == 0.f);
    CHECK(FromRight(with, with.nextBadShot.x1) == doctest::Approx(6.f));

    options.showsReplayButtons = false;
    HudButtonsPanelGeometry without = HudButtonsPanelLayoutFor(options);
    for (int row = 0; row < kHudReplayRows; row++) {
        CHECK(without.replayBack[row].IsEmpty());
        CHECK(without.replayForward[row].IsEmpty());
    }
    CHECK(without.replayRowsHeight == 0.f);
    CHECK(without.width < with.width);
    // ▷ stays the same distance from the right edge: placed by that edge, it doesn't move.
    CHECK(FromRight(without, without.nextBadShot.x0) == doctest::Approx(FromRight(with, with.nextBadShot.x0)));
    float y = (with.replayBack[0].y0 + with.replayBack[0].y1) * 0.5f;
    CHECK(HudButtonsPanelControlAt(without, with.replayBack[0].x0 + 2.f, y) != HudControl::ReplayBack);

    options.showsReplayButtons = true;
    options.isKillSteps = true;
    HudButtonsPanelGeometry kills = HudButtonsPanelLayoutFor(options);
    CHECK(kills.badShotCounter.x1 - kills.badShotCounter.x0 > with.badShotCounter.x1 - with.badShotCounter.x0);
    CHECK(kills.nextBadShot.x0 == kills.badShotCounter.x1);
    CHECK(kills.width > with.width);

    // No history file or no player: only the replay buttons. Nothing at all: not drawn.
    options.showsSteps = false;
    HudButtonsPanelGeometry replayOnly = HudButtonsPanelLayoutFor(options);
    CHECK(replayOnly.previousBadShot.IsEmpty());
    CHECK(replayOnly.nextBadShot.IsEmpty());
    CHECK(replayOnly.width > 0.f);
    options.showsReplayButtons = false;
    CHECK(HudButtonsPanelLayoutFor(options).width == 0.f);
}

TEST_CASE("kill line: above the buttons, its two views at the right; the buttons stay put") {
    HudButtonsPanelOptions options;
    options.isKillSteps = true;
    HudButtonsPanelGeometry without = HudButtonsPanelLayoutFor(options);
    options.hasKillLine = true;
    HudButtonsPanelGeometry g = HudButtonsPanelLayoutFor(options);
    CHECK(g.killLineHeight == kHudKillLineHeight);
    // Over the replay buttons stacked above the row (5 and 10 s), clear of them.
    CHECK(g.replayRowsHeight > 0.f);
    CHECK(g.killLine.y1 == -g.replayRowsHeight);
    CHECK(g.killLine.y0 == -g.replayRowsHeight - kHudKillLineHeight);
    CHECK(g.killLine.y1 <= g.replayBack[kHudReplayRows - 1].y0);
    CHECK(g.killLine.y0 == -g.AboveHeight());
    CHECK(g.killLine.x1 == g.width);
    CHECK(g.width >= 360.f);  // the line needs the room
    CHECK(g.victimView.x1 < g.width);
    CHECK(g.killerView.x1 < g.victimView.x0);
    CHECK(g.victimView.y0 >= g.killLine.y0);
    CHECK(g.victimView.y1 <= g.killLine.y1);
    float y = (g.victimView.y0 + g.victimView.y1) * 0.5f;
    CHECK(HudButtonsPanelControlAt(g, (g.victimView.x0 + g.victimView.x1) * 0.5f, y) == HudControl::VictimView);
    CHECK(HudButtonsPanelControlAt(g, (g.killerView.x0 + g.killerView.x1) * 0.5f, y) == HudControl::KillerView);
    // The row doesn't move for it: same height, ◁ ▷ the same distance from the right edge.
    CHECK(g.rowHeight == without.rowHeight);
    CHECK(g.nextBadShot.y0 == without.nextBadShot.y0);
    CHECK(FromRight(g, g.nextBadShot.x0) == doctest::Approx(FromRight(without, without.nextBadShot.x0)));
    CHECK(FromRight(g, g.previousBadShot.x0) == doctest::Approx(FromRight(without, without.previousBadShot.x0)));
    // No steps, no kill line.
    options.showsSteps = false;
    CHECK(HudButtonsPanelLayoutFor(options).killLine.IsEmpty());
    CHECK(std::string(HudControlName(HudControl::VictimView)) == "victim_view");
    CHECK(std::string(HudControlName(HudControl::MenuToggle)) == "menu");
    CHECK(std::string(HudControlName(HudControl::MenuKillSheet)) == "menu_kill_sheet");
}

TEST_CASE("buttons panel: docked on top of the main panel, right edges lined up, and back there when dropped near") {
    HudRect main = {1200.f, 400.f, 1560.f, 684.f};
    HudRect row = HudDockedButtonsRow(main, 220.f, 28.f, 22.f, 2.f, 1920.f, 1080.f);
    CHECK(row.x1 == main.x1);
    CHECK(row.x0 == main.x1 - 220.f);
    CHECK(row.y1 == main.y0 - 2.f);
    CHECK(row.y0 == main.y0 - 30.f);
    // At the screen's top: the row keeps room for the kill line above it, over the main panel's top.
    HudRect top = {1200.f, 10.f, 1560.f, 294.f};
    row = HudDockedButtonsRow(top, 220.f, 28.f, 22.f, 2.f, 1920.f, 1080.f);
    CHECK(row.y0 == 22.f);
    // A main panel wider than the screen's left part: the row stays on screen.
    HudRect left = {-50.f, 400.f, 100.f, 684.f};
    row = HudDockedButtonsRow(left, 220.f, 28.f, 22.f, 2.f, 1920.f, 1080.f);
    CHECK(row.x0 == 0.f);

    // The snap: within 12 units at the scale, both ways.
    CHECK(HudIsNearDock(1560.f, 370.f, 1560.f, 370.f, 1.f));
    CHECK(HudIsNearDock(1570.f, 362.f, 1560.f, 370.f, 1.f));
    CHECK_FALSE(HudIsNearDock(1575.f, 370.f, 1560.f, 370.f, 1.f));
    CHECK(HudIsNearDock(1575.f, 370.f, 1560.f, 370.f, 1.5f));
    CHECK_FALSE(HudIsNearDock(1560.f, 300.f, 1560.f, 370.f, 1.f));
}

namespace {

// A folder in %TEMP%, removed afterwards.
struct SheetFolder {
    std::wstring base;
    SheetFolder() {
        static int counter = 0;
        wchar_t temp[MAX_PATH] = {};
        GetTempPathW(MAX_PATH, temp);
        base = std::wstring(temp) + L"hud_tests_sheet_" + std::to_wstring(GetCurrentProcessId()) + L"_" +
               std::to_wstring(counter++);
        DeleteTree(base);
        CreateDirectoryW(base.c_str(), nullptr);
    }
    ~SheetFolder() { DeleteTree(base); }
};

std::string Contents(const std::wstring& path) {
    std::string bytes, error;
    REQUIRE_MESSAGE(ReadFileBytes(path, &bytes, &error), error);
    return bytes;
}

}  // namespace

TEST_CASE("kill sheet file: written next to the demo, never over one that's there") {
    SheetFolder folder;
    std::wstring path = folder.base + L"\\match.kills.xlsx";
    std::wstring fallback = folder.base + L"\\appdata\\cs-demo-ui\\sheets";
    KillSheetWrite write = WriteKillSheetFile(path, fallback, "first");
    CHECK(write.result == KillSheetResult::Written);
    CHECK(write.path == path);
    CHECK(Contents(path) == "first");
    CHECK_FALSE(FileExists(path + L".partial"));
    // Pressed again, or the viewer has written in it: kept as it is.
    write = WriteKillSheetFile(path, fallback, "second");
    CHECK(write.result == KillSheetResult::AlreadyThere);
    CHECK(write.path == path);
    CHECK(Contents(path) == "first");
    CHECK_FALSE(DirectoryExists(fallback));
}

TEST_CASE("kill sheet file: where the demo's folder can't be written, in the fallback folder, made as needed") {
    SheetFolder folder;
    // The demo's "folder" is a file: nothing can be created in it.
    std::wstring blocker = folder.base + L"\\read-only";
    std::string error;
    REQUIRE(WriteFileAtomic(blocker, blocker + L".tmp", "x", &error));
    std::wstring path = blocker + L"\\match.kills.xlsx";
    std::wstring fallback = folder.base + L"\\appdata\\cs-demo-ui\\sheets";
    KillSheetWrite write = WriteKillSheetFile(path, fallback, "sheet");
    CHECK(write.result == KillSheetResult::WrittenToFallback);
    CHECK(write.path == fallback + L"\\match.kills.xlsx");
    CHECK(Contents(write.path) == "sheet");
    // One in the fallback folder is kept too.
    write = WriteKillSheetFile(path, fallback, "again");
    CHECK(write.result == KillSheetResult::AlreadyThere);
    CHECK(Contents(fallback + L"\\match.kills.xlsx") == "sheet");
    // Neither can be written, or there's no fallback folder: why, and no file.
    std::wstring nowhere = blocker + L"\\sheets";
    write = WriteKillSheetFile(folder.base + L"\\read-only\\other.kills.xlsx", nowhere, "sheet");
    CHECK(write.result == KillSheetResult::Failed);
    CHECK(write.error.find("read-only\\other.kills.xlsx") != std::string::npos);
    CHECK(write.error.find("read-only\\sheets") != std::string::npos);
    write = WriteKillSheetFile(folder.base + L"\\read-only\\other.kills.xlsx", L"", "sheet");
    CHECK(write.result == KillSheetResult::Failed);
    CHECK(KillSheetFallbackFolder(L"C:\\Users\\a\\AppData\\Local\\cs-demo-ui") ==
          L"C:\\Users\\a\\AppData\\Local\\cs-demo-ui\\sheets");
    CHECK(KillSheetFallbackFolder(L"").empty());
}

TEST_CASE("the data folder: LOCALAPPDATA's cs-demo-ui, none without it") {
    std::wstring before = GetEnv(L"LOCALAPPDATA");
    SetEnvironmentVariableW(L"LOCALAPPDATA", L"C:\\Users\\a\\AppData\\Local");
    CHECK(HudDataFolder() == L"C:\\Users\\a\\AppData\\Local\\cs-demo-ui");
    SetEnvironmentVariableW(L"LOCALAPPDATA", nullptr);
    CHECK(HudDataFolder().empty());
    SetEnvironmentVariableW(L"LOCALAPPDATA", before.empty() ? nullptr : before.c_str());
}
