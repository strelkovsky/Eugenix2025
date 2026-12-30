#pragma once

#include <filesystem>

namespace Eugenix::Vulkan::Capture
{
    struct Options
    {
        std::filesystem::path screenshot, video, directory;
        int shotFrame{}, startFrame{}, fps = 60;
    };

    struct CameraOptions
    {
        std::filesystem::path record, play;
        bool loop{};
        unsigned warmup{};
    };

    struct RenderDocOptions
    {
        bool enabled{}, open{};
        int frame = -1;
    };
} // namespace Eugenix::Vulkan::Capture
