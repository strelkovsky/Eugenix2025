#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/UI/LearnOpenGL/Advanced.h"
#include <random>
namespace Eugenix::Vulkan::Tutorial
{

    class LearnOpenGLWeightedOITApp final : public RasterLesson
    {
      public:
        LearnOpenGLWeightedOITApp(const char* title, int frames) : RasterLesson(title, frames)
        {
            _config.vulkan.features.independentBlend = true;
            _config.vulkan.demoteToHelper = true;
        }

      private:
        struct alignas(16) OpaqueParams
        {
            alignas(16) glm::vec4 rect{};
            alignas(16) float depth{};
            alignas(16) glm::vec4 tint{};
        };
        Pass<OpaqueParams> _opaque{{"WeightedOIT_opaque.vert", "WeightedOIT_opaque.frag"}};
        struct alignas(16) TransparentParams
        {
            alignas(16) glm::vec4 rect{};
            alignas(16) float depth{};
            alignas(16) glm::vec4 tint{};
            alignas(16) int weighted{};
        };
        Pass<TransparentParams> _transparent{
            {"WeightedOIT_transparent.vert", "WeightedOIT_transparent.frag"}};
        struct alignas(16) ScreenParams
        {
            alignas(16) int mode{};
        };
        Pass<ScreenParams> _screen{{"WeightedOIT_screen.vert", "WeightedOIT_screen.frag"}};

      protected:
        Status prepareSample() override
        {

            VkExtent2D size{targetWidth, targetHeight};
            EX_ASSIGN(_opaqueColor, texture(size));
            EX_ASSIGN(_accumulation, texture(size));
            EX_ASSIGN(_revealage, texture(size, VK_FORMAT_R16_SFLOAT));
            EX_ASSIGN(_depth, texture(size, depthFormat));
            return {};
        }

        Status drawSample() override
        {

            if (width() <= 0 || height() <= 0)
                return {};
            clearColor(0.035f, 0.055f, 0.09f, 1.0f);

            EX_TRY(begin({_opaqueColor}, _depth));
            select(_array);
            use(_opaque);
            EX_TRY(draw(_opaque, {-0.12f, -0.8f, 0.24f, 1.6f}, -0.2f, {0.24f, 0.25f, 0.27f, 1.0f}));

            const bool weighted = _settings.mode != 0;
            end();
            EX_TRY(begin({_accumulation, _revealage}, _depth, false, nullptr, 0, true));
            EX_TRY(rendering.clearColor(1, {{1, 1, 1, 1}}, rendering.area()));
            if (!weighted)
            {
                end();
                EX_TRY(begin({_opaqueColor}, _depth, true));
            }
            _transparent.program.depthWrite = false;
            _transparent.program.blend = weighted ? Blend::Weighted : Blend::Alpha;
            use(_transparent);
            _transparent.params.weighted = weighted;
            const std::array<glm::vec4, 3> rectangles = {
                {{-0.8f, -0.5f, 1.0f, 1.0f}, {-0.5f, -0.25f, 1.0f, 1.0f}, {-0.2f, -0.5f, 1.0f, 1.0f}}};
            const std::array<glm::vec3, 3> colors = {
                {{1.0f, 0.12f, 0.1f}, {0.15f, 0.85f, 0.2f}, {0.12f, 0.35f, 1.0f}}};
            for (int i = 0; i < 3; ++i)
            {
                const int index = _settings.reverse ? 2 - i : i;
                EX_TRY(draw(_transparent, rectangles[index], 0.6f - index * 0.5f,
                            glm::vec4(colors[index], _settings.alpha)));
            }

            end();
            sample(_opaqueColor);
            sample(_accumulation);
            sample(_revealage);
            EX_TRY(start(false));

            use(_screen);

            _screen.params.mode = _settings.mode;

            bindings.textures[0] = _opaqueColor;
            bindings.textures[1] = _accumulation;
            bindings.textures[2] = _revealage;
            EX_TRY(vertices(3));

            end();
            return {};
        }

        Status drawGui() override
        {
            Sandbox::UI::DrawWeightedOIT(_settings);
            return {};
        }

      private:
        Status draw(auto& program, const glm::vec4& rect, float depth, const glm::vec4& tint)
        {
            program.params.rect = rect;
            program.params.depth = depth;
            program.params.tint = tint;
            EX_TRY(vertices(6));
            return {};
        }

        static constexpr int targetWidth = 800;
        static constexpr int targetHeight = 600;

        Mesh _array;

        Texture* _depth{};
        Texture* _opaqueColor{};
        Texture* _accumulation{};
        Texture* _revealage{};
        Sandbox::UI::WeightedOITSettings _settings;
    };
} // namespace Eugenix::Vulkan::Tutorial
