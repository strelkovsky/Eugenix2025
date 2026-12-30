#pragma once
#include "SampleApp.h"
namespace Eugenix::Vulkan::Tutorial
{
    class EnvironmentApp : public SampleApp
    {
      protected:
        using SampleApp::SampleApp;
        Status prepareEnvironment()
        {
            const auto directory = fs::path(SANDBOX_ASSETS) / "Textures/Skybox";
            EX_ASSIGN(environment, loadCubemap(Sandbox::SkyboxPaths(directory)));
            return {};
        }
        Status beginEnvironment()
        {
            EX_TRY(begin({color}, depth));
            EX_TRY(fullscreen("sky.frag", {.cube = environment}));
            return {};
        }
        Texture* environment{};
    };
} // namespace Eugenix::Vulkan::Tutorial
