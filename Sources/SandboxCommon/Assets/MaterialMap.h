#pragma once

#include <filesystem>

namespace Eugenix::Sandbox
{
    // External material textures repeat and use a full mip chain in both sandboxes.
    struct MaterialMap
    {
        std::filesystem::path path;
        bool srgb{};
    };
} // namespace Eugenix::Sandbox
