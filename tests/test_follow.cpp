#include <doctest/doctest.h>

#include "hud_follow.h"

namespace {

constexpr uint64_t kMe = 76561198000000001ULL;
constexpr uint64_t kMate = 76561198000000002ULL;
constexpr uint64_t kEnemy = 76561198000000003ULL;

struct Run {
    HudFollow follow;
    double now = 0.0;

    HudFollowEvent Frame(uint64_t spectated, bool isAlive = true, bool isSeek = false, bool canAct = true,
                         bool isPresent = true) {
        now += 1.0 / 60.0;
        HudFollowInput input;
        input.spectated = spectated;
        input.isTargetPresent = isPresent;
        input.isTargetAlive = isAlive;
        input.isSeek = isSeek;
        input.canAct = canAct;
        input.nowSeconds = now;
        return follow.Update(input);
    }
};

}  // namespace

TEST_CASE("follow: nobody to follow does nothing") {
    Run run;
    run.follow.Start(0);
    CHECK_FALSE(run.follow.IsActive());
    CHECK(run.Frame(kEnemy) == HudFollowEvent::None);
}

TEST_CASE("follow: the camera goes to the player once they're in the demo and alive, then stays") {
    Run run;
    run.follow.Start(kMe);
    CHECK(run.Frame(kEnemy, false, false, true, false) == HudFollowEvent::None);
    CHECK(run.Frame(kEnemy, false) == HudFollowEvent::None);
    CHECK(run.Frame(kEnemy) == HudFollowEvent::Spectate);
    CHECK(run.Frame(kEnemy) == HudFollowEvent::None);
    run.now += kHudFollowRetrySeconds;
    CHECK(run.Frame(kEnemy) == HudFollowEvent::Spectate);
    for (int i = 0; i < 100; i++) {
        CHECK(run.Frame(kMe) == HudFollowEvent::None);
    }
    CHECK(run.follow.Target() == kMe);
}

TEST_CASE("follow: not while fast-forwarding through a seek, where the command would be lost") {
    Run run;
    run.follow.Start(kMe);
    CHECK(run.Frame(kEnemy, true, false, false) == HudFollowEvent::None);
    CHECK(run.Frame(kEnemy, true, false, true) == HudFollowEvent::Spectate);
}

TEST_CASE("follow: after a death CS2 moves the camera on; it goes back once they're alive again") {
    Run run;
    run.follow.Start(kMe);
    run.Frame(kMe);
    run.Frame(kMe, false);
    CHECK(run.Frame(kMate, false) == HudFollowEvent::None);
    for (int i = 0; i < 60; i++) {
        CHECK(run.Frame(kMate, false) == HudFollowEvent::None);
    }
    CHECK(run.Frame(kMate, true) == HudFollowEvent::Spectate);
    CHECK(run.Frame(kMe) == HudFollowEvent::None);
    CHECK(run.follow.Target() == kMe);
}

TEST_CASE("follow: a death and the camera moving on in the same frame is still CS2's doing") {
    Run run;
    run.follow.Start(kMe);
    run.Frame(kMe);
    CHECK(run.Frame(kEnemy, false) == HudFollowEvent::None);
    CHECK(run.follow.Target() == kMe);
    CHECK(run.Frame(kEnemy, true) == HudFollowEvent::Spectate);
}

TEST_CASE("follow: the viewer moving the camera while the player is alive follows the new player") {
    Run run;
    run.follow.Start(kMe);
    run.Frame(kMe);
    CHECK(run.Frame(kMate) == HudFollowEvent::SwitchedByHand);
    CHECK(run.follow.Target() == kMate);
    run.Frame(kMate, false);
    run.Frame(kEnemy, false);
    CHECK(run.Frame(kEnemy, true) == HudFollowEvent::Spectate);
    CHECK(run.follow.Target() == kMate);
}

TEST_CASE("follow: the free camera pauses it; back on a player, that one is followed") {
    Run run;
    run.follow.Start(kMe);
    run.Frame(kMe);
    CHECK(run.Frame(0) == HudFollowEvent::Paused);
    for (int i = 0; i < 100; i++) {
        CHECK(run.Frame(0, true, i == 50) == HudFollowEvent::None);
    }
    CHECK(run.Frame(kMe) == HudFollowEvent::None);
    CHECK(run.Frame(0) == HudFollowEvent::Paused);
    CHECK(run.Frame(kEnemy) == HudFollowEvent::SwitchedByHand);
    CHECK(run.follow.Target() == kEnemy);
}

TEST_CASE("follow: a seek that lands on someone else goes back to the player") {
    Run run;
    run.follow.Start(kMe);
    run.Frame(kMe);
    CHECK(run.Frame(kEnemy, true, true, false) == HudFollowEvent::None);
    CHECK(run.Frame(kEnemy, true, false, true) == HudFollowEvent::Spectate);
    CHECK(run.follow.Target() == kMe);
}

TEST_CASE("follow: a jump to a teammate's shot makes them the player followed") {
    Run run;
    run.follow.Start(kMe);
    run.Frame(kMe);
    run.Frame(kMe, false);
    run.Frame(kMate, false);
    CHECK(run.follow.Choose(kMate));
    CHECK(run.follow.Target() == kMate);
    CHECK(run.Frame(kMate, true, true) == HudFollowEvent::None);
    for (int i = 0; i < 120; i++) {
        REQUIRE(run.Frame(kMate) == HudFollowEvent::None);
    }
    CHECK(run.Frame(kMe, true, true) == HudFollowEvent::Spectate);
    CHECK(run.follow.Target() == kMate);
    CHECK_FALSE(run.follow.Choose(kMate));
    CHECK_FALSE(run.follow.Choose(0));
    HudFollow off;
    off.Start(0);
    CHECK_FALSE(off.Choose(kMate));
    CHECK(off.Target() == 0);
}
