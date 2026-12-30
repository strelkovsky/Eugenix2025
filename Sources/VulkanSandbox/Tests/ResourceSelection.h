#pragma once

#include <cstddef>
#include <string>

namespace Eugenix::Vulkan
{
    struct ResourceSelection
    {
        std::string name;
        int mip{}, layer{};
        std::size_t offset{};
    };
} // namespace Eugenix::Vulkan
