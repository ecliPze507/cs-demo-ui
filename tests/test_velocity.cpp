#include <doctest/doctest.h>

#include "hud_velocity.h"

namespace {

constexpr float kTick = 1.f / 64.f;

HudVelocityInput At(int tick, float x, float y = 0.f) {
    HudVelocityInput input;
    input.tick = tick;
    input.pawnIndex = 5;
    input.x = x;
    input.y = y;
    return input;
}

HudVelocityInput WithNetworked(HudVelocityInput input, float vx, float vy = 0.f) {
    input.hasNetworkedVelocity = true;
    input.networkedX = vx;
    input.networkedY = vy;
    return input;
}

// Moves at `speed` u/s along x, one snapshot every `ticksPerSnapshot` ticks, from tick 100.
float RunSteady(HudVelocityTracker& tracker, float speed, int ticksPerSnapshot, int ticks) {
    for (int tick = 100; tick < 100 + ticks; tick++) {
        int snapshotTick = tick - (tick - 100) % ticksPerSnapshot;
        tracker.Update(At(tick, (snapshotTick - 100) * kTick * speed));
    }
    return tracker.Last().speed;
}

}  // namespace

TEST_CASE("No history reports 0, not a spike") {
    HudVelocityTracker tracker;
    const HudVelocityResult& result = tracker.Update(At(100, 5000.f));
    CHECK(result.speed == 0.f);
    CHECK(result.source == HudSpeedSource::Zero);
}

TEST_CASE("Steady movement, one snapshot per tick") {
    HudVelocityTracker tracker;
    CHECK(RunSteady(tracker, 250.f, 1, 20) == doctest::Approx(250.f).epsilon(0.001));
    CHECK(tracker.Last().source == HudSpeedSource::Delta);
}

TEST_CASE("Three ticks per snapshot uses the real gap, not one tick") {
    HudVelocityTracker tracker;
    for (int ticks = 25; ticks <= 31; ticks++) {
        tracker.Reset();
        CHECK(RunSteady(tracker, 250.f, 3, ticks) == doctest::Approx(250.f).epsilon(0.001));
    }
}

TEST_CASE("GOTV snapshots every 6-7 ticks: one interval, so a stop shows within one snapshot") {
    // Seen in pro GOTV demos: positions change every 6 or 7 ticks.
    HudVelocityTracker tracker;
    int snapshotTicks[] = {100, 106, 113, 119, 126, 132};
    float x = 0.f;
    int previous = 100;
    for (int snapshot : snapshotTicks) {
        x += (snapshot - previous) * kTick * 250.f;
        for (int tick = previous + 1; tick <= snapshot; tick++) {
            tracker.Update(At(tick, tick == snapshot ? x : x - (snapshot - previous) * kTick * 250.f));
        }
        previous = snapshot;
    }
    CHECK(tracker.Last().speed == doctest::Approx(250.f).epsilon(0.001));

    // A counter-strafe: the next snapshot moved at 50 u/s on average. The reading follows at once rather than being
    // averaged with the 250 u/s before it.
    x += 6 * kTick * 50.f;
    for (int tick = 133; tick <= 138; tick++) {
        tracker.Update(At(tick, tick == 138 ? x : x - 6 * kTick * 50.f));
    }
    CHECK(tracker.Last().speed == doctest::Approx(50.f).epsilon(0.001));
}

TEST_CASE("TrueView prediction rollbacks don't read as 50% or 150% speed") {
    // Seen in-game (Ancient, tick 45610+): the spectated player's position moves every tick, and every few ticks
    // snaps back to the exact value of two ticks earlier before moving on.
    HudVelocityTracker tracker;
    auto truePosition = [](int tick) { return (tick - 100) * kTick * 250.f; };
    for (int tick = 100; tick < 160; tick++) {
        bool isRollback = tick % 4 == 2 && tick >= 102;
        tracker.Update(At(tick, isRollback ? truePosition(tick - 2) : truePosition(tick)));
        if (tick >= 110) {
            CHECK(tracker.Last().speed == doctest::Approx(250.f).epsilon(0.05));
        }
    }
}

TEST_CASE("A rollback to a position between earlier samples is skipped too") {
    // Seen in-game (Mirage, tick 46073): the correction lands between two earlier positions, not on one of them.
    HudVelocityTracker tracker;
    auto truePosition = [](float tick) { return (tick - 100.f) * kTick * 250.f; };
    for (int tick = 100; tick < 160; tick++) {
        bool isRollback = tick % 5 == 3 && tick >= 103;
        tracker.Update(At(tick, isRollback ? truePosition(tick - 1.5f) : truePosition((float)tick)));
        if (tick >= 110) {
            CHECK(tracker.Last().speed == doctest::Approx(250.f).epsilon(0.05));
        }
    }
}

TEST_CASE("A slow reversal (A/D strafe) still counts") {
    HudVelocityTracker tracker;
    float x = 0.f;
    for (int tick = 100; tick < 110; tick++) {
        x += kTick * 60.f;
        tracker.Update(At(tick, x));
    }
    for (int tick = 110; tick < 120; tick++) {
        x -= kTick * 60.f;
        tracker.Update(At(tick, x));
    }
    CHECK(tracker.Last().speed == doctest::Approx(60.f).epsilon(0.05));
}

TEST_CASE("Interpolation jitter is averaged over the window") {
    // Seen in-game: positions read per frame wobble around the networked path by about a unit.
    HudVelocityTracker tracker;
    for (int tick = 100; tick < 140; tick++) {
        float jitter = (tick % 2 == 0) ? 0.5f : -0.5f;
        tracker.Update(At(tick, (tick - 100) * kTick * 250.f + jitter));
        if (tick >= 100 + kHudDeltaWindow) {
            CHECK(tracker.Last().speed == doctest::Approx(250.f).epsilon(0.08));
        }
    }
}

TEST_CASE("Diagonal movement counts both horizontal axes, not z") {
    HudVelocityTracker tracker;
    tracker.Update(At(100, 0.f, 0.f));
    HudVelocityInput input = At(101, 3.f * kTick * 100.f, 4.f * kTick * 100.f);
    input.z = 50.f;
    // z changes by 50 units in one tick: 3200 u/s, still under the axis cap.
    CHECK(tracker.Update(input).speed == doctest::Approx(500.f).epsilon(0.001));
}

TEST_CASE("Paused: the same tick holds the last value") {
    HudVelocityTracker tracker;
    RunSteady(tracker, 200.f, 1, 10);
    float held = tracker.Last().speed;
    for (int i = 0; i < 50; i++) {
        tracker.Update(At(109, 12345.f));
    }
    CHECK(tracker.Last().speed == held);
}

TEST_CASE("Guards reset to 0") {
    HudVelocityTracker tracker;

    SUBCASE("tick going backwards") {
        RunSteady(tracker, 200.f, 1, 10);
        CHECK(tracker.Update(At(50, 0.f)).source == HudSpeedSource::Zero);
    }
    SUBCASE("seek forward") {
        RunSteady(tracker, 200.f, 1, 10);
        CHECK(tracker.Update(At(109 + kHudMaxTickJump + 1, 0.f)).source == HudSpeedSource::Zero);
    }
    SUBCASE("teleport above the axis cap") {
        RunSteady(tracker, 200.f, 1, 10);
        CHECK(tracker.Update(At(110, 10000.f)).source == HudSpeedSource::Zero);
    }
    SUBCASE("interpolation frame changed") {
        HudVelocityInput a = At(100, 0.f);
        a.hasInterpolationFrame = true;
        a.interpolationFrame = 1;
        tracker.Update(a);
        HudVelocityInput b = At(101, 3.f);
        b.hasInterpolationFrame = true;
        b.interpolationFrame = 2;
        CHECK(tracker.Update(b).source == HudSpeedSource::Zero);
    }
    SUBCASE("dead") {
        RunSteady(tracker, 200.f, 1, 10);
        HudVelocityInput dead = At(110, 10.f);
        dead.isAlive = false;
        CHECK(tracker.Update(dead).speed == 0.f);
    }
    SUBCASE("another pawn") {
        RunSteady(tracker, 200.f, 1, 10);
        HudVelocityInput other = At(110, 500.f);
        other.pawnIndex = 7;
        CHECK(tracker.Update(other).source == HudSpeedSource::Zero);
        other.tick = 111;
        other.x += 2.f;
        CHECK(tracker.Update(other).speed == doctest::Approx(128.f));
    }
}

TEST_CASE("Standing still reads 0 after a few ticks without movement") {
    HudVelocityTracker tracker;
    RunSteady(tracker, 200.f, 1, 10);
    float x = 9 * kTick * 200.f;
    for (int tick = 110; tick <= 110 + kHudStationaryTicks; tick++) {
        tracker.Update(At(tick, x));
    }
    CHECK(tracker.Last().speed == 0.f);
}

TEST_CASE("A filled networked velocity is used") {
    HudVelocityTracker tracker;
    tracker.Update(WithNetworked(At(100, 0.f), 120.f, 160.f));
    const HudVelocityResult& result = tracker.Update(WithNetworked(At(101, 1.f), 120.f, 160.f));
    CHECK(result.source == HudSpeedSource::Networked);
    CHECK(result.speed == doctest::Approx(200.f));
    CHECK(result.isNetworkedTrusted);

    // Trusted and stopping: 0 is a real reading.
    CHECK(tracker.Update(WithNetworked(At(102, 1.f), 0.f)).speed == 0.f);
    CHECK(tracker.Last().source == HudSpeedSource::Networked);
}

TEST_CASE("A declared but empty networked field falls back to deltas") {
    HudVelocityTracker tracker;
    float speed = 250.f;
    for (int tick = 100; tick < 100 + kHudEmptyFieldSnapshots + 3; tick++) {
        tracker.Update(WithNetworked(At(tick, (tick - 100) * kTick * speed), 0.f));
    }
    CHECK_FALSE(tracker.Last().isNetworkedTrusted);
    CHECK(tracker.Last().source == HudSpeedSource::Delta);
    CHECK(tracker.Last().speed == doctest::Approx(speed).epsilon(0.001));
}

TEST_CASE("An insane networked value is ignored") {
    HudVelocityTracker tracker;
    tracker.Update(WithNetworked(At(100, 0.f), 9000.f));
    CHECK(tracker.Update(WithNetworked(At(101, 2.f), 9000.f)).source == HudSpeedSource::Delta);
}
