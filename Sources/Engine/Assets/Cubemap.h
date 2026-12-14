#pragma once

#include "DecodedImage.h"
#include "Engine/Imaging/ImageData.h"
#include <array>

namespace Eugenix::Assets
{
    using CubemapPaths = std::array<std::filesystem::path, 6>;

    [[nodiscard]] inline std::expected<Imaging::ImageData, std::string> LoadCubemap(const CubemapPaths& paths)
    {
        Imaging::ImageData cube{0, 0, 4, 6, {}};
        for (const auto& path : paths)
        {
            auto face = LoadImage(path, ImageChannels::RGBA);
            if (!face)
                return std::unexpected(face.error());
            if (face->width != face->height || (cube.width && cube.width != face->width))
                return std::unexpected("Invalid cubemap face dimensions in " + path.string());

            if (!cube.width)
            {
                cube.width = cube.height = face->width;
                cube.pixels.reserve(face->size() * paths.size());
            }
            const auto* pixels = face->pixels.get();
            cube.pixels.insert(cube.pixels.end(), pixels, pixels + face->size());
        }
        return cube;
    }
} // namespace Eugenix::Assets
