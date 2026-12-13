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
        Result<> prepareSample() override
        {
            EX_TRY(prepareScene());
            return {};
        }

        Result<> drawSample() override
        {
            begin({color}, depth);
            EX_TRY(drawScene());

            end();
            return {};
        }

        Result<> drawGui() override
        {

            editLights();
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
