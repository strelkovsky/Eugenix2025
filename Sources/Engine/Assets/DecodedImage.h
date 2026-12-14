#pragma once

#include <stb_image.h>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <string>

namespace Eugenix::Assets
{
    enum class ImageChannels
    {
        Original,
        RGBA
    };

    struct ImageData
    {
        int width{}, height{}, channels{};
        std::unique_ptr<uint8_t[], decltype(&stbi_image_free)> pixels{nullptr, stbi_image_free};

        std::size_t size() const
        {
            return std::size_t(width) * height * channels;
        }
    };

    [[nodiscard]] inline std::expected<ImageData, std::string>
    LoadImage(const std::filesystem::path& path, ImageChannels channels = ImageChannels::Original)
    {
        const auto name = path.string();
        const int requested = channels == ImageChannels::RGBA ? STBI_rgb_alpha : STBI_default;
        ImageData image;
        image.pixels.reset(stbi_load(name.c_str(), &image.width, &image.height, &image.channels, requested));
        if (!image.pixels || image.width <= 0 || image.height <= 0)
            return std::unexpected("Cannot decode image " + name);

        // stb reports the number of source channels even when converting to RGBA.
        if (requested != STBI_default)
            image.channels = requested;
        return image;
    }
} // namespace Eugenix::Assets
