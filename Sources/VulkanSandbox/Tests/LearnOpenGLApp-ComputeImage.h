#pragma once
#include "Tutorials/RasterLesson.h"
#include <random>
namespace Eugenix::Vulkan::Tutorial
{

    class LearnOpenGLComputeImageApp final : public RasterLesson
    {
      public:
        LearnOpenGLComputeImageApp(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) ScreenParams
        {
            int unused{};
        };
        Pass<ScreenParams> _screen{{"ComputeImage_screen.vert", "ComputeImage_screen.frag"}};
        struct alignas(16) ComputeParams
        {
            alignas(16) float time{};
            alignas(16) int mode{};
        };
        Kernel<ComputeParams> _compute{"ComputeImage_compute.comp"};

      protected:
        Result<> prepareSample() override
        {

            EX_ASSIGN(_texture, texture({imageWidth, imageHeight}));
            _texture->nearest = true;
            return {};
        }

        void update(float deltaTime) override
        {
            if (!_paused)
                _time += std::min(deltaTime, 0.1f);
        }

        Result<> drawSample() override
        {

            if (width() <= 0 || height() <= 0)
                return {};

            _compute.params.time = _time;
            _compute.params.mode = _mode;

            _texture->transition(cmd, VK_IMAGE_LAYOUT_GENERAL);
            bindings.output = _texture;
            EX_TRY(run(_compute, (imageWidth + 7) / 8, (imageHeight + 7) / 8));

            sample(_texture);
            start(false);
            bindings.output = nullptr;
            use(_screen);

            bindings.textures[0] = _texture;
            select(_array);
            EX_TRY(vertices(3));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(400, 150), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Compute Image");
            const char* modes[] = {"Gradient", "Work groups", "Local invocations"};
            ImGui::Combo("View", &_mode, modes, IM_ARRAYSIZE(modes));
            ImGui::Checkbox("Pause", &_paused);
            ImGui::Text("Image %d x %d; groups 8 x 8", imageWidth, imageHeight);
            ImGui::End();
            return {};
        }

      private:
        static constexpr int imageWidth = 513;
        static constexpr int imageHeight = 377;

        Mesh _array;
        Texture* _texture{};
        float _time{};
        int _mode{};
        bool _paused{};
    };
} // namespace Eugenix::Vulkan::Tutorial
