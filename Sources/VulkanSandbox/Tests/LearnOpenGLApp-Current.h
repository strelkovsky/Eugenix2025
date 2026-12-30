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
        Status prepareSample() override
        {
            EX_TRY(prepareScene());
            EX_TRY(prepareEnvironment());
            return {};
        }

        Status drawSample() override
        {
            EX_TRY(beginEnvironment());
            EX_TRY(drawScene());
            end();
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
