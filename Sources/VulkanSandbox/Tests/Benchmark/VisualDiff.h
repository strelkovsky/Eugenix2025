#pragma once

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <format>
#include "Render/Capture/Writer.h"
#include "Render/Vulkan/ImageData.h"

namespace Eugenix::Vulkan::Visual
{
    // Compare the displayed 8-bit RGB values. Swapchain alpha carries no scene information.
    inline Result<> compare(const std::filesystem::path& reference, const std::filesystem::path& current,
                            const std::filesystem::path& difference, unsigned tolerance)
    {
        ImageData a, b;
        EX_ASSIGN(a, loadRgba(reference));
        EX_ASSIGN(b, loadRgba(current));
        if (a.width != b.width || a.height != b.height)
            return fail(ErrorKind::Asset, std::format("Image sizes differ: {}x{} and {}x{}",
                                                      a.width, a.height, b.width, b.height));

        Capture::Job map;
        map.screenshot = difference;
        map.width = a.width;
        map.height = a.height;
        map.rgba = true;
        map.pixels.resize(a.size());

        uint64_t changed{}, absolute{}, squared{};
        unsigned peak{};
        unsigned left = map.width, top = map.height, right{}, bottom{};
        for (size_t i = 0; i < a.size(); i += 4)
        {
            unsigned pixel{};
            for (size_t c = 0; c < 3; ++c)
            {
                const unsigned delta = std::abs(int(a.pixels[i + c]) - int(b.pixels[i + c]));
                absolute += delta;
                squared += delta * delta;
                pixel = std::max(pixel, delta);
            }
            peak = std::max(peak, pixel);
            if (pixel > tolerance)
            {
                ++changed;
                const auto x = unsigned(i / 4 % map.width);
                const auto y = unsigned(i / 4 / map.width);
                left = std::min(left, x);
                right = std::max(right, x);
                top = std::min(top, y);
                bottom = std::max(bottom, y);
                // Red to yellow above tolerance, blue for smaller differences, black for identical pixels.
                map.pixels[i] = 255;
                map.pixels[i + 1] = uint8_t(std::min(255u, 3 * pixel));
            }
            else if (pixel)
                map.pixels[i + 2] = uint8_t(std::min(210u, 48 + 8 * pixel));
        }

        Capture::Writer writer;
        EX_TRY(writer.push(std::move(map)));
        EX_TRY(writer.finish());
        const double channels = double(a.size() / 4) * 3;
        std::printf("Visual %d %d %llu %u %.10f %.10f %u %u %u %u\n", a.width, a.height,
                    static_cast<unsigned long long>(changed), peak, absolute / channels, std::sqrt(squared / channels),
                    changed ? left : 0, changed ? top : 0, right, bottom);
        return {};
    }

    // No window, assets directory or Vulkan device is required for offline comparisons.
    inline int compareFiles(int argc, char** argv)
    {
        if (argc != 6)
            return 2;
        const std::string_view value = argv[5];
        unsigned tolerance{};
        auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), tolerance);
        if (error != std::errc{} || end != value.data() + value.size() || tolerance > 255)
            return 2;
        std::error_code ec;
        const auto output = std::filesystem::absolute(argv[4], ec);
        if (ec || output.extension() != ".png")
            return 2;
        auto result = compare(argv[2], argv[3], output, tolerance);
        if (!result)
        {
            std::fprintf(stderr, "%s\n", result.error().message.c_str());
            return 1;
        }
        return 0;
    }
} // namespace Eugenix::Vulkan::Visual
