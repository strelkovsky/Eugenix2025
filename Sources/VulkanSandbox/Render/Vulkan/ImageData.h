#pragma once

#include "Result.h"
#include "Engine/Assets/DecodedImage.h"

namespace Eugenix::Vulkan
{
    using ImageData = Assets::ImageData;

    inline Result<ImageData> loadRgba(const std::filesystem::path& path)
    {
        auto image = Assets::LoadImage(path, Assets::ImageChannels::RGBA);
        if (!image)
            return fail(ErrorKind::Asset, image.error());
        return std::move(*image);
    }
} // namespace Eugenix::Vulkan
