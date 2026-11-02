#include <doctest/doctest.h>

#include "maths.h"

TEST_CASE("ClampToRange keeps values inside the range") {
    CHECK(ClampToRange(0.5f, 0.f, 1.f) == 0.5f);
    CHECK(ClampToRange(-1.f, 0.f, 1.f) == 0.f);
    CHECK(ClampToRange(2.f, 0.f, 1.f) == 1.f);
    CHECK(ClampToRange(0.f, 0.f, 1.f) == 0.f);
    CHECK(ClampToRange(1.f, 0.f, 1.f) == 1.f);
}

TEST_CASE("ClampToRange returns the minimum when the range is inverted") {
    CHECK(ClampToRange(0.5f, 1.f, 0.f) == 1.f);
}
