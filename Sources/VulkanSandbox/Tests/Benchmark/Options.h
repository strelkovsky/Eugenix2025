#pragma once

#include <filesystem>

namespace Eugenix::Vulkan::Benchmark
{
    struct Options
    {
        std::filesystem::path csv;
        unsigned warmup = 60;
    };
} // namespace Eugenix::Vulkan::Benchmark
