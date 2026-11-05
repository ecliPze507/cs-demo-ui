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
    // Not in the demo yet (warmup, connecting), or dead: nothing.
    CHECK(run.Frame(kEnemy, false, false, true, false) == HudFollowEvent::None);
    CHECK(run.Frame(kEnemy, false) == HudFollowEvent::None);
    // Alive: the camera goes to them; again every half second while it hasn't got there.
    CHECK(run.Frame(kEnemy) == HudFollowEvent::Spectate);
    CHECK(run.Frame(kEnemy) == HudFollowEvent::None);
    run.now += kHudFollowRetrySeconds;
    CHECK(run.Frame(kEnemy) == HudFollowEvent::Spectate);
    // There: nothing more.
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
    run.Frame(kMe, false);                                   // dies, the camera still on them
    CHECK(run.Frame(kMate, false) == HudFollowEvent::None);  // CS2 moves it to a teammate
    for (int i = 0; i < 60; i++) {
        CHECK(run.Frame(kMate, false) == HudFollowEvent::None);  // dead for the rest of the round
    }
    CHECK(run.Frame(kMate, true) == HudFollowEvent::Spectate);  // next round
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
    // And stays with them: their death and the next round bring the camera back to them, not to kMe.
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
        CHECK(run.Frame(0, true, i == 50) == HudFollowEvent::None);  // a seek doesn't end it either
    }
    CHECK(run.Frame(kMe) == HudFollowEvent::None);  // back on the same player: on with it
    CHECK(run.Frame(0) == HudFollowEvent::Paused);
    CHECK(run.Frame(kEnemy) == HudFollowEvent::SwitchedByHand);
    CHECK(run.follow.Target() == kEnemy);
}

TEST_CASE("follow: a seek that lands on someone else goes back to the player") {
    Run run;
    run.follow.Start(kMe);
    run.Frame(kMe);
    // The seek lands with the camera on someone else, the player alive there: not the viewer's doing.
    CHECK(run.Frame(kEnemy, true, true, false) == HudFollowEvent::None);
    CHECK(run.Frame(kEnemy, true, false, true) == HudFollowEvent::Spectate);
    CHECK(run.follow.Target() == kMe);
}

TEST_CASE("follow: a jump to a teammate's shot makes them the player followed") {
    // Review of 5 Nov 2026: I died, CS2 moved the camera to my mate, ▷ jumped to my mate's shot. At that time I was
    // alive again, and the follow put the camera back on me.
    Run run;
    run.follow.Start(kMe);
    run.Frame(kMe);
    run.Frame(kMe, false);
    run.Frame(kMate, false);
    CHECK(run.follow.Choose(kMate));
    CHECK(run.follow.Target() == kMate);
    // The jump's seek, the camera on the mate (its own spectate): nothing to do, frame after frame.
    CHECK(run.Frame(kMate, true, true) == HudFollowEvent::None);
    for (int i = 0; i < 120; i++) {
        REQUIRE(run.Frame(kMate) == HudFollowEvent::None);
    }
    // A seek that put the camera on me instead: back to the mate.
    CHECK(run.Frame(kMe, true, true) == HudFollowEvent::Spectate);
    CHECK(run.follow.Target() == kMate);
    // Already them, nobody, or following nobody: no change.
    CHECK_FALSE(run.follow.Choose(kMate));
    CHECK_FALSE(run.follow.Choose(0));
    HudFollow off;
    off.Start(0);
    CHECK_FALSE(off.Choose(kMate));
    CHECK(off.Target() == 0);
}
