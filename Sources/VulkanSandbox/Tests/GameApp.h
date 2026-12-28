#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/UI/Game.h"

namespace Eugenix::Vulkan::Tutorial
{
    class GameApp final : public RasterLesson
    {
      public:
        GameApp(const char* title, int frames) : RasterLesson(title, frames)
        {
            _config.window = {title, 1440, 900};
            _config.debug.showRenderStats = false;
            _config.vulkan.demoteToHelper = true;
            maxDraws = 2;
            uniformBytesPerDraw = sizeof(Sandbox::Range::Frame);
        }

      private:
        Sandbox::Range::Controls controlsState;
        Pass<Sandbox::Range::Frame> range{{"Game.vert", "Game.frag"}};

        Result<> prepareSample() override
        {
            encodedOutput = true;
            return {};
        }
        void update(float dt) override
        {
            const auto& io = ImGui::GetIO();
            controlsState.update(dt, getKeys(), {io.MousePos.x,io.MousePos.y}, {io.DisplaySize.x,io.DisplaySize.y},
                                 float(width())/height(), getMouseButtons()[GLFW_MOUSE_BUTTON_RIGHT],
                                 !io.WantCaptureMouse && ImGui::IsMouseClicked(0));
        }
        Result<> drawGui() override
        {
            controlsState.hud();
            return {};
        }
        Result<> drawSample() override
        {
            auto& game = controlsState.game;
            game.prepare(float(width())/height());
            range.params = game.frame;
            start();
            use(range);
            EX_TRY(vertices(36,game.count));
            end();
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
