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
        void prepareSample() override
        {
            prepareScene();
            enabled = false;
        }

        void drawSample() override
        {
            begin({color}, depth);
            Program p;
            p.cull = enabled ? (mode ? VK_CULL_MODE_FRONT_BIT : VK_CULL_MODE_BACK_BIT) : 0;
            drawScene(p);
            end();
        }

        void drawGui() override
        {
            if (ImGui::IsKeyPressed(ImGuiKey_F2, false))
                enabled = !enabled;
            editLights();
        }
        void sceneControls() override
        {

            toggle("Face culling");
            options("Cull", "Back\0Front\0");
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
