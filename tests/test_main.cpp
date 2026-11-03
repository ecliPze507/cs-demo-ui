// doctest runner. Each test_*.cpp holds the tests for one plugin or launcher unit; none of them needs CS2.
// "hud_tests.exe --replay run.csv" replays a logged in-game run instead (replay.cpp).
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <cstring>

#include "replay.h"

int main(int argc, char** argv) {
    if (argc > 1 && strcmp(argv[1], "--replay") == 0) {
        return RunReplay(argc, argv);
    }

    doctest::Context context(argc, argv);
    return context.run();
}
