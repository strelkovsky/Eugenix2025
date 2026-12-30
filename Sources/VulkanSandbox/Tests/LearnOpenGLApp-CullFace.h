#pragma once
#include "LearnOpenGLApp-Base.h"

namespace Eugenix::Vulkan::Tutorial
{
    class LearnOpenGLCullFaceApp final : public LearnOpenGLAppBase
    {
      public:
        LearnOpenGLCullFaceApp(const char* title, int frames)
            : LearnOpenGLAppBase(title, LearnCullFace, frames)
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
            p.cull = enabled ? (mode ? VK_CULL_MODE_FRONT_BIT : VK_CULL_MODE_BACK_BIT) : 0;
            EX_TRY(drawScene(p));
            end();
            return {};
        }

        Status drawGui() override
        {
            if (ImGui::IsKeyPressed(ImGuiKey_F2, false))
                enabled = !enabled;
            editLights();
            return {};
        }
        void sceneControls() override
        {

            toggle("Face culling");
            options("Cull", "Back\0Front\0");
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
