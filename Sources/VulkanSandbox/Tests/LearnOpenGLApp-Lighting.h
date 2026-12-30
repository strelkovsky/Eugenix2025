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
        Status prepareSample() override
        {
            EX_TRY(prepareScene());
            return {};
        }

        Status drawSample() override
        {
            EX_TRY(begin({color}, depth));
            EX_TRY(drawScene());

            end();
            return {};
        }

        Status drawGui() override
        {

            editLights();
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
