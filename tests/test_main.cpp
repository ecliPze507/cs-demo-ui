// doctest runner. Each test_*.cpp holds the tests for one plugin or launcher unit; none of them needs CS2.
// "hud_tests.exe --replay run.csv" replays a logged in-game run instead (replay.cpp), "--index file.hudhist" lists a
// history file's bursts as the HUD indexes them (index_dump.cpp).
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <cstring>

#include "index_dump.h"
#include "replay.h"

int main(int argc, char** argv) {
    if (argc > 1 && strcmp(argv[1], "--replay") == 0) {
        return RunReplay(argc, argv);
    }
    if (argc > 1 && strcmp(argv[1], "--index") == 0) {
        return RunIndexDump(argc, argv);
    }

    doctest::Context context(argc, argv);
    return context.run();
}
