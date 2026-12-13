#pragma once
#include "LearnOpenGLApp-Base.h"

namespace Eugenix::Vulkan::Tutorial
{
    class LearnOpenGLSkyboxApp final : public LearnOpenGLAppBase
    {
      public:
        LearnOpenGLSkyboxApp(const char* title, int frames) : LearnOpenGLAppBase(title, LearnSkybox, frames)
        {
        }

      private:
        void prepareSample() override
        {
            prepareScene();
            prepareEnvironment();
        }

        void drawSample() override
        {
            beginEnvironment();
            drawScene();
            end();
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
