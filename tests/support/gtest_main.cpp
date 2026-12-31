// The test executables' main: GoogleTest's gtest_main, plus one report file per process.
//
// ctest runs one process per test case. In GoogleTest's directory mode (GTEST_OUTPUT="xml:<dir>/")
// a process picks "<exe>.xml", "<exe>_1.xml", ... at start-up and writes it at exit, so processes
// of one executable running side by side (ctest --parallel) pick the same name and overwrite each
// other's report. Here the directory form becomes a name no other process can pick. Every other
// form of the flag, and an explicit --gtest_output, behave as under gtest_main.

#include <chrono>
#include <filesystem>
#include <string>

#include <gtest/gtest.h>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

int main(int argc, char **argv) {
    const std::string output = GTEST_FLAG_GET(output);
    if (output.rfind("xml:", 0) == 0 && (output.back() == '/' || output.back() == '\\')) {
#ifdef _WIN32
        const auto pid = _getpid();
#else
        const auto pid = getpid();
#endif
        // The clock as well as the process id: an id is reused within one run on Windows.
        const auto ticks = std::chrono::system_clock::now().time_since_epoch().count();
        GTEST_FLAG_SET(output, output + std::filesystem::path(argv[0]).stem().string() + "-" +
                                   std::to_string(pid) + "-" + std::to_string(ticks) + ".xml");
    }
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
