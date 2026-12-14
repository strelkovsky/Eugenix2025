#pragma once

#include "Engine/Assets/Cubemap.h"

namespace Eugenix::Sandbox
{
    inline Assets::CubemapPaths SkyboxPaths(const std::filesystem::path& directory)
    {
        return {directory / "right.jpg", directory / "left.jpg", directory / "top.jpg",
                directory / "bottom.jpg", directory / "front.jpg", directory / "back.jpg"};
    }
} // namespace Eugenix::Sandbox
