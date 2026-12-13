#pragma once
#include "LearnOpenGLApp-Base.h"

namespace Eugenix::Vulkan::Tutorial
{
    class LearnOpenGLFramebuffersApp final : public LearnOpenGLAppBase
    {
      public:
        LearnOpenGLFramebuffersApp(const char* title, int frames)
            : LearnOpenGLAppBase(title, LearnFramebuffers, frames)
        {
        }

      private:
        Result<> present() override
        {
            EX_TRY(SampleApp::present());
            // The second quad occupies [-.3,.3] by [.7,1] in the original NDC.
            VkViewport inset{.35f * extent.width, 0, .3f * extent.width, .15f * extent.height, 0, 1};
            vkCmdSetViewport(cmd, 0, 1, &inset);
            EX_TRY(SampleApp::present());
            return {};
        }
        Result<> prepareSample() override
        {
            EX_TRY(prepareScene());
            enabled = false;
            return {};
        }

        Result<> drawSample() override
        {
            begin({color}, depth);
            Program p;
            p.cull = enabled ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE;
            EX_TRY(drawScene(p));
            end();
            return {};
        }

        Result<> drawGui() override
        {
            if (ImGui::IsKeyPressed(ImGuiKey_F2, false))
                enabled = !enabled;
            for (int i = 0; i < 5; i++)
                if (ImGui::IsKeyPressed(ImGuiKey(ImGuiKey_1 + i)))
                    mode = i;
            ImGui::SetNextWindowPos({60, 60}, ImGuiCond_FirstUseEver);
            ImGui::Begin("Select FB pipeline");
            options("Pipeline", "Simple\0Color inverse\0Grayscale\0Kernel\0Blur\0");
            ImGui::Text("Selected - %d\n1 - Simple\n2 - ColorInverse\n3 - GrayScale\n4 - Kernel\n5 - Blur",
                        mode + 1);
            ImGui::End();
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
