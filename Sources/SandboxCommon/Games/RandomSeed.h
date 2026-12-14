#pragma once

#include <chrono>
#include <cstdint>

namespace Eugenix::Sandbox::Games
{
    inline uint32_t RandomSeed()
    {
        return static_cast<uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count());
    }
} // namespace Eugenix::Sandbox::Games
