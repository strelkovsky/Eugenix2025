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
