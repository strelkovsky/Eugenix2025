#pragma once
#include "SampleApp.h"
namespace Eugenix::Vulkan::Tutorial
{
    class EnvironmentApp : public SampleApp
    {
      protected:
        using SampleApp::SampleApp;
        Result<> prepareEnvironment()
        {
            auto folder = fs::path(SANDBOX_ASSETS) / "Textures/Skybox";
            constexpr std::array names = {"right", "left", "top", "bottom", "front", "back"};
            std::vector<uint8_t> data;
            uint32_t size = 0;
            for (auto name : names)
            {
                auto path = folder / (std::string(name) + ".jpg");
                ImageData image;
                EX_ASSIGN(image, loadRgba(path));
                if (image.extent.width != image.extent.height || (size && size != image.extent.width))
                    return fail(ErrorKind::Asset, "Invalid skybox face: " + path.string());
                size = image.extent.width;
                data.insert(data.end(), image.pixels.get(), image.pixels.get() + image.size());
            }
            EX_ASSIGN(environment, texture({size, size}, VK_FORMAT_R8G8B8A8_UNORM, 6));
            EX_TRY(queueUpload(environment, data.data(), data.size()));
            return {};
        }
        Result<> beginEnvironment()
        {
            begin({color}, depth);
            EX_TRY(fullscreen("sky.frag", {.cube = environment}));
            return {};
        }
        Texture* environment{};
    };
} // namespace Eugenix::Vulkan::Tutorial
