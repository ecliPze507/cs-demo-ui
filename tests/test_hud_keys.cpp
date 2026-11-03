#include <doctest/doctest.h>

#include "hud_keys.h"

namespace {

constexpr uint64_t W = 1 << 3;
constexpr uint64_t A = 1 << 9;
constexpr uint64_t D = 1 << 10;

uint64_t KeysAt(int slot, int tick) {
    uint64_t buttons = 0xdead;
    REQUIRE(HudKeysAt(slot, tick, &buttons));
    return buttons;
}

bool Known(int slot, int tick) {
    uint64_t buttons = 0;
    return HudKeysAt(slot, tick, &buttons);
}

}  // namespace

TEST_CASE("Keys are kept by the tick they ran on") {
    HudKeysReset();
    HudKeysOnCommand(3, 100, 5000, W, true);
    HudKeysOnCommand(3, 101, 5001, W | A, false);
    HudKeysOnCommand(3, 102, 5002, A, false);
    HudKeysOnCommand(3, 103, 5003, D, false);

    // The screen shows tick 5001 while tick 5003 is already decoded: the keys of 5001, not the latest.
    CHECK(KeysAt(3, 5001) == (W | A));
    CHECK(KeysAt(3, 5003) == D);
    uint64_t latest = 0;
    REQUIRE(HudKeysLatest(3, &latest));
    CHECK(latest == D);
}

TEST_CASE("A tick without a command of its own shows the last one before it") {
    HudKeysReset();
    HudKeysOnCommand(1, 10, 2000, W, true);
    HudKeysOnCommand(1, 11, 2003, A, false);
    CHECK(KeysAt(1, 2002) == W);
    CHECK(KeysAt(1, 2010) == A);
    // Nothing before the first command.
    CHECK_FALSE(Known(1, 1999));
    // Nor further back than the history keeps.
    CHECK_FALSE(Known(1, 2003 + kHudKeysHistoryTicks));
}

TEST_CASE("Deltas without a full command first are unknown") {
    HudKeysReset();
    HudKeysOnCommand(2, 50, 700, W, false);
    HudKeysOnCommand(2, 51, 701, W, false);
    CHECK_FALSE(Known(2, 701));
    uint64_t latest = 0;
    CHECK_FALSE(HudKeysLatest(2, &latest));

    HudKeysOnCommand(2, 52, 702, A, true);
    CHECK(KeysAt(2, 702) == A);
}

TEST_CASE("A jump in command numbers makes the keys unknown until a full command") {
    HudKeysReset();
    HudKeysOnCommand(4, 100, 9000, W, true);
    HudKeysOnCommand(4, 101, 9001, W, false);

    SUBCASE("forwards, past the allowed gap (a seek ahead)") {
        HudKeysOnCommand(4, 101 + kHudKeysMaxCommandGap + 1, 9500, A, false);
    }
    SUBCASE("backwards (a seek back)") {
        HudKeysOnCommand(4, 40, 8000, A, false);
    }
    CHECK_FALSE(Known(4, 9001));
    CHECK_FALSE(Known(4, 9500));
    CHECK_FALSE(Known(4, 8000));

    // Following deltas still sit on the stale baseline.
    HudKeysOnCommand(4, 400, 9600, D, false);
    CHECK_FALSE(Known(4, 9600));
}

TEST_CASE("After a seek, the full commands of the new position count, however many tick jumps follow") {
    HudKeysReset();
    HudKeysOnCommand(5, 1000, 20000, W, true);
    HudKeysOnCommand(5, 1001, 20001, W, false);
    // The game seeks: it decodes the full command of the snapshot it lands on, then the deltas after it. Its demo tick
    // bounces meanwhile, which the keys don't depend on.
    HudKeysOnCommand(5, 5000, 129220, A, true);
    HudKeysOnCommand(5, 5001, 129221, A | W, false);
    HudKeysOnCommand(5, 5002, 129222, D, false);
    CHECK(KeysAt(5, 129221) == (A | W));
    CHECK(KeysAt(5, 129222) == D);
    // The keys from before the seek are gone.
    CHECK_FALSE(Known(5, 20001));
}

TEST_CASE("Small gaps and repeats in the numbering keep the keys known") {
    HudKeysReset();
    HudKeysOnCommand(6, 10, 100, W, true);
    HudKeysOnCommand(6, 10, 100, W, false);  // repeated
    HudKeysOnCommand(6, 13, 103, A, false);  // two commands missing
    CHECK(KeysAt(6, 103) == A);
    CHECK(KeysAt(6, 101) == W);
}

TEST_CASE("Slots are independent and out-of-range slots are ignored") {
    HudKeysReset();
    HudKeysOnCommand(0, 1, 10, W, true);
    HudKeysOnCommand(1, 1, 10, A, false);
    HudKeysOnCommand(-1, 1, 10, D, true);
    HudKeysOnCommand(kHudKeysMaxSlots, 1, 10, D, true);
    CHECK(KeysAt(0, 10) == W);
    CHECK_FALSE(Known(1, 10));
    CHECK_FALSE(Known(-1, 10));
    CHECK_FALSE(Known(kHudKeysMaxSlots, 10));
}
