#pragma once
#include "LearnOpenGLApp-Base.h"

namespace Eugenix::Vulkan::Tutorial
{
    class LearnOpenGLLightingApp final : public LearnOpenGLAppBase
    {
      public:
        LearnOpenGLLightingApp(const char* title, int frames)
            : LearnOpenGLAppBase(title, LearnLighting, frames)
        {
        }

      private:
        void prepareSample() override
        {
            prepareScene();
        }

        void drawSample() override
        {
            begin({color}, depth);
            drawScene();

            end();
        }

        void drawGui() override
        {

            editLights();
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
