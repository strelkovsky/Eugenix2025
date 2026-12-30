#include "Runner/TestRunner.h"
#include "Benchmark/VisualDiff.h"

#include <string_view>

int main(int argc, char** argv)
{
    using Eugenix::Vulkan::Runner::TestRunner;

    const std::string_view first = argc > 1 ? argv[1] : "";
    if (first == "--compare-png")
        return Eugenix::Vulkan::Visual::compareFiles(argc, argv);
    if (argc == 2 && (first == "--list" || first == "--list-all"))
    {
        TestRunner::list(first == "--list");
        return 0;
    }

    TestRunner runner;
    if (!runner.parse(argc, argv))
        return 2;
    return runner.launch();
}
