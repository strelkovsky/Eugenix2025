#pragma once
#include "LearnOpenGLApp-Base.h"
#include "SandboxCommon/UI/LearnOpenGL/Advanced.h"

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
        Status present() override
        {
            EX_TRY(SampleApp::present());
            // The second quad occupies [-.3,.3] by [.7,1] in the original NDC.
            VkViewport inset{.35f * extent.width, 0, .3f * extent.width, .15f * extent.height, 0, 1};
            EX_TRY(rendering.setViewport(inset));
            EX_TRY(SampleApp::present());
            return {};
        }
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
            p.cull = enabled ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE;
            EX_TRY(drawScene(p));
            end();
            return {};
        }

        Status drawGui() override
        {
            if (ImGui::IsKeyPressed(ImGuiKey_F2, false))
                enabled = !enabled;
            for (int i = 0; i < 5; i++)
                if (ImGui::IsKeyPressed(ImGuiKey(ImGuiKey_1 + i)))
                    mode = i;
            ImGui::SetNextWindowPos({60, 60}, ImGuiCond_FirstUseEver);
            Sandbox::UI::DrawFramebufferPipeline(mode, true);
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
