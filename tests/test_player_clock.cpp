#include <doctest/doctest.h>

#include "hud_player_clock.h"

TEST_CASE("player clock: the newest tick the player's simulation time reached, from frame to frame") {
    struct Frame {
        int shown, simulation, position;
    };
    const Frame frames[] = {{0, 3, 3},    {1, 4, 4},    {2, 5, 5},    {3, 6, 6},    {4, 4, 5},    {5, 8, 8},
                            {6, 9, 9},    {7, 10, 10},  {8, 8, 9},    {9, 12, 12},  {10, 10, 12}, {11, 14, 14},
                            {12, 12, 14}, {13, 13, 14}, {14, 17, 17}, {15, 15, 16}, {16, 19, 19}};
    HudPlayerClock clock;
    const int base = 45796;
    int behind = 0;
    for (const Frame& f : frames) {
        int tick = clock.Update(1, 171, true, false, base + f.shown, base + f.simulation);
        CHECK(tick >= base + f.position);
        CHECK(tick <= base + f.position + 1);
        behind += tick != base + f.position;
        CHECK(clock.Lead() == tick - (base + f.shown));
    }
    CHECK(behind == 3);
    CHECK(clock.HasRunAhead());

    CHECK(clock.Update(1, 171, true, false, base + 16, base + 19) == base + 19);
    CHECK(clock.Update(1, 171, true, true, base + 900, base + 903) == base + 900);
    CHECK(clock.Lead() == 0);
    CHECK(clock.Update(1, 171, true, false, base + 901, base + 901) == base + 901);
    CHECK(clock.Update(1, 171, true, false, base + 902, base + 905) == base + 905);
    CHECK(clock.Update(2, 172, true, false, base + 903, base + 903) == base + 903);
    CHECK(clock.Update(2, 172, false, false, base + 904, base + 909) == base + 904);
    CHECK(clock.Update(2, 172, true, false, base + 905, base + 905) == base + 905);
    clock.Update(2, 172, true, false, base + 906, base + 909);
    CHECK(clock.Update(2, 172, true, false, base + 100, base + 100) == base + 100);
    CHECK(clock.Update(2, 172, true, false, base + 101, base + 101 + kHudPlayerClockMaxLead + 1) == base + 101);
    CHECK(clock.Update(2, 172, true, false, -1, base + 101) == -1);

    clock.Reset();
    CHECK_FALSE(clock.HasRunAhead());
    CHECK(clock.Update(1, 171, true, false, 500, 500) == 500);
    CHECK_FALSE(clock.HasRunAhead());
    for (int i = 0; i < 12; i++) {
        clock.Update(1, 171, true, false, 501, 502);
    }
    clock.Update(1, 171, true, false, 502, 502);
    CHECK(clock.Lead() == 0);
    for (int t = 503; t < 506; t++) {
        clock.Update(1, 171, true, false, t, t + 1);
    }
    clock.Update(1, 171, true, false, 506, 506);
    CHECK_FALSE(clock.HasRunAhead());
    for (int t = 600; t <= 612; t += 4) {
        clock.Update(1, 171, true, false, t, t + 2);
    }
    CHECK(clock.HasRunAhead());
}
