#pragma once
#include "LearnOpenGLApp-Base.h"

namespace Eugenix::Vulkan::Tutorial
{
    class LearnOpenGLStencilApp final : public LearnOpenGLAppBase
    {
      public:
        LearnOpenGLStencilApp(const char* title, int frames) : LearnOpenGLAppBase(title, LearnStencil, frames)
        {
        }

      private:
        Status prepareSample() override
        {
            EX_TRY(prepareScene());
            enabled = false;
            return {};
        }

        Status drawSample() override
        {
            EX_TRY(begin({color}, depth));
            Program p;
            p.stencil = Stencil::Mark;
            EX_TRY(drawScene(p));
            if (enabled)
            {
                p.stencil = Stencil::Outline;
                p.depthWrite = false;
                for (const auto& part : suit)
                    EX_TRY(object(part.shape, scale(mat4(1), vec3(.105f)), {.05f, .8f, .55f, 1}, 2, p));
                if (suit.empty())
                    EX_TRY(object(cube, world({}, vec3(.53f), radians(elapsed * 25.f)), {.05f, .8f, .55f, 1},
                                  2, p));
            }
            end();
            return {};
        }

        Status drawGui() override
        {
            editLights();
            return {};
        }
        void sceneControls() override
        {

            toggle("Stencil outline");
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
