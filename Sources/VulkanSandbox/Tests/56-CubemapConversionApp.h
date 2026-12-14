#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/Imaging/Environment.h"

namespace Eugenix::Vulkan::Tutorial
{

    class OGLDevCubemap56App final : public RasterLesson
    {
      public:
        OGLDevCubemap56App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) ProgramParams
        {
            alignas(16) glm::mat4 inverseProjection{};
            alignas(16) glm::mat4 inverseView{};
            alignas(16) int displayMode{};
        };
        Pass<ProgramParams> _program{{"CubemapConversion.vert", "CubemapConversion.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(createTextures());
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
        }

        Result<> drawSample() override
        {

            clearColor(0.0f, 0.0f, 0.0f, 1.0f);
            start();

            const auto projection =
                perspectiveNO(glm::radians(65.0f), float(width()) / float(height()), 0.1f, 100.0f);
            use(_program);
            _program.params.inverseProjection = glm::inverse(projection);
            _program.params.inverseView = glm::inverse(_camera.CalculateViewMatrix());

            _program.params.displayMode = _displayMode;
            bindings.textures[0] = _panorama;
            bindings.textures[1] = _cubemap;
            select(_vertexArray);
            EX_TRY(vertices(3));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(390.0f, 130.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 56: Cubemap conversion");
            const char* modes[] = {"Split comparison", "Panorama", "Cubemap"};
            ImGui::SetNextItemWidth(160.0f);
            ImGui::Combo("Display", &_displayMode, modes, IM_ARRAYSIZE(modes));
            ImGui::TextUnformatted("Left: panorama. Right: generated cubemap.");
            ImGui::TextUnformatted("Hold RMB to look around; WASD / Q,E: move.");
            ImGui::TextUnformatted("The background responds to rotation only.");
            ImGui::End();
            return {};
        }

      private:
        Result<> createTextures()
        {
            const auto panorama = Sandbox::Environment::SkyPanorama();
            EX_ASSIGN(_panorama, pixels(panorama, VK_FORMAT_R8G8B8A8_UNORM));
            _panorama->panorama = true;
            EX_ASSIGN(_cubemap, pixels(Sandbox::Environment::SkyCube(panorama), VK_FORMAT_R8G8B8A8_UNORM));
            return {};
        }

        Camera _camera{glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, 0.0f, 3.0f, 0.12f};
        Mesh _vertexArray;

        Texture* _panorama{};
        Texture* _cubemap{};
        int _displayMode{};
    };
} // namespace Eugenix::Vulkan::Tutorial
