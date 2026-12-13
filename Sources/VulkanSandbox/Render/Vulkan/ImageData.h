#pragma once

#include "Result.h"
#include <filesystem>
#include <memory>
#include <stb_image.h>

namespace Eugenix::Vulkan
{
    struct ImageData
    {
        VkExtent2D extent{};
        std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels{nullptr, stbi_image_free};

        size_t size() const
        {
            return size_t(extent.width) * extent.height * STBI_rgb_alpha;
        }
    };

    inline Result<ImageData> loadRgba(const std::filesystem::path& path)
    {
        int width{}, height{};
        ImageData image;
        image.pixels.reset(stbi_load(path.string().c_str(), &width, &height, nullptr, STBI_rgb_alpha));
        if (!image.pixels || width <= 0 || height <= 0)
            return fail(ErrorKind::Asset, "Failed to load " + path.string());
        image.extent = {uint32_t(width), uint32_t(height)};
        return image;
    }
} // namespace Eugenix::Vulkan
