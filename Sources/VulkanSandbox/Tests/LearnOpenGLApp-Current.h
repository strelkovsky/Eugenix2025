#pragma once
#include "LearnOpenGLApp-Base.h"

namespace Eugenix::Vulkan::Tutorial
{
    class LearnOpenGLCurrentApp final : public LearnOpenGLAppBase
    {
      public:
        LearnOpenGLCurrentApp(const char* title, int frames) : LearnOpenGLAppBase(title, LearnCurrent, frames)
        {
        }

      private:
        Result<> prepareSample() override
        {
            EX_TRY(prepareScene());
            EX_TRY(prepareEnvironment());
            return {};
        }

        Result<> drawSample() override
        {
            EX_TRY(beginEnvironment());
            EX_TRY(drawScene());
            end();
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
