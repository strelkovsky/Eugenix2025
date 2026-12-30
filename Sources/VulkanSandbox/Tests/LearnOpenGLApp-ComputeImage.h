#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/UI/LearnOpenGL/Advanced.h"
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
        Status prepareSample() override
        {

            EX_ASSIGN(_texture, texture({imageWidth, imageHeight}));
            _texture->nearest = true;
            return {};
        }

        void update(float deltaTime) override
        {
            if (!_settings.paused)
                _time += std::min(deltaTime, 0.1f);
        }

        Status drawSample() override
        {

            if (width() <= 0 || height() <= 0)
                return {};

            _compute.params.time = _time;
            _compute.params.mode = _settings.mode;

            _texture->transition(cmd, VK_IMAGE_LAYOUT_GENERAL);
            bindings.output = _texture;
            EX_TRY(run(_compute, (imageWidth + 7) / 8, (imageHeight + 7) / 8));

            sample(_texture);
            EX_TRY(start(false));
            bindings.output = nullptr;
            use(_screen);

            bindings.textures[0] = _texture;
            select(_array);
            EX_TRY(vertices(3));

            end();
            return {};
        }

        Status drawGui() override
        {
            Sandbox::UI::DrawComputeImage(_settings, imageWidth, imageHeight);
            return {};
        }

      private:
        static constexpr int imageWidth = 513;
        static constexpr int imageHeight = 377;

        Mesh _array;
        Texture* _texture{};
        float _time{};
        Sandbox::UI::ComputeImageSettings _settings;
    };
} // namespace Eugenix::Vulkan::Tutorial
