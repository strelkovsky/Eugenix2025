#pragma once
#include "SampleApp.h"
namespace Eugenix::Vulkan::Tutorial
{
    class EnvironmentApp : public SampleApp
    {
      protected:
        using SampleApp::SampleApp;
        void prepareEnvironment()
        {
            auto folder = fs::path(SANDBOX_ASSETS) / "Textures/Skybox";
            constexpr std::array names = {"right", "left", "top", "bottom", "front", "back"};
            std::vector<uint8_t> data;
            int size = 0;
            for (auto name : names)
            {
                auto path = folder / (std::string(name) + ".jpg");
                int w, h, n;
                std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> image(
                    stbi_load(path.string().c_str(), &w, &h, &n, 4), stbi_image_free);
                if (!image || w != h || (size && size != w))
                    throw std::runtime_error("Invalid skybox face: " + path.string());
                size = w;
                data.insert(data.end(), image.get(), image.get() + size_t(w) * h * 4);
            }
            environment = texture({uint32_t(size), uint32_t(size)}, VK_FORMAT_R8G8B8A8_UNORM, 6);
            queueUpload(environment, data.data(), data.size());
        }
        void beginEnvironment()
        {
            begin({color}, depth);
            fullscreen("sky.frag", {.cube = environment});
        }
        Texture* environment{};
    };
} // namespace Eugenix::Vulkan::Tutorial
