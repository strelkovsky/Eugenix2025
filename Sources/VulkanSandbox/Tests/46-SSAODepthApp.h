#pragma once
#include "Tutorials/RasterLesson.h"
#include <random>
namespace Eugenix::Vulkan::Tutorial
{
    class OGLDevSSAO46App final : public RasterLesson
    {
      public:
        OGLDevSSAO46App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) GeometryParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 view{};
            alignas(16) glm::mat4 projection{};
            alignas(16) glm::vec3 tint{};
        };
        Pass<GeometryParams> _geometry{{"SSAODepth_geometry.vert", "SSAODepth_geometry.frag"}};
        struct alignas(16) AoParams
        {
            alignas(16) glm::mat4 projection{};
            alignas(16) glm::mat4 inverseProjection{};
            alignas(16) glm::vec4 kernel[32]{};
            alignas(16) float radius{};
            alignas(16) float bias{};
        };
        Pass<AoParams> _ao{{"SSAODepth_ao.vert", "SSAODepth_ao.frag"}};
        struct alignas(16) BlurParams
        {
            alignas(16) glm::mat4 inverseProjection{};
            alignas(16) float radius{};
        };
        Pass<BlurParams> _blur{{"SSAODepth_blur.vert", "SSAODepth_blur.frag"}};
        struct alignas(16) FinalParams
        {
            alignas(16) glm::mat4 view{};
            alignas(16) glm::mat4 inverseProjection{};
            alignas(16) int mode{};
            alignas(16) float intensity{};
            alignas(16) float screenWidth{};
        };
        Pass<FinalParams> _final{{"SSAODepth_final.vert", "SSAODepth_final.frag"}};
        Texture *_position{}, *_normal{}, *_albedo{}, *_raw{}, *_filtered{};
        Result<> resizeSample() override
        {

            EX_ASSIGN(_normal, texture(extent));
            EX_ASSIGN(_position, texture(extent, VK_FORMAT_D32_SFLOAT));
            EX_ASSIGN(_albedo, texture(extent, VK_FORMAT_R8G8B8A8_UNORM));
            EX_ASSIGN(_raw, texture(extent, VK_FORMAT_R16_SFLOAT));
            EX_ASSIGN(_filtered, texture(extent, VK_FORMAT_R16_SFLOAT));
            for (auto target : {_position, _normal, _albedo, _raw, _filtered})
                target->nearest = true;
            return {};
        }

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(uploadGeometry(Geometry::CreateBox(2, 2, 2), Geometry::VertexFormat::Textured,
                                  _meshVao, _indexCount));
            createKernel();
            return {};
        }
        void update(float dt) override
        {
            _camera.keyControl(getKeys(), dt);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_animate)
                _time += dt;
        }

        Result<> drawSample() override
        {

            const auto view = _camera.CalculateViewMatrix();
            const auto projection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f);
            const auto inverseProjection = glm::inverse(projection);

            begin({_normal, _albedo}, _position);
            clearColor(0, 0, 0, 0);
            use(_geometry);
            _geometry.params.view = view;
            _geometry.params.projection = projection;
            select(_meshVao);
            EX_TRY(drawScene());
            end();
            sample(_position);
            sample(_normal);
            sample(_albedo);
            select(_screenVao);
            bindings.textures[0] = _position;
            bindings.textures[1] = _normal;
            begin({_raw});
            use(_ao);
            _ao.params.projection = projection;
            _ao.params.inverseProjection = inverseProjection;
            _ao.params.radius = _radius;
            _ao.params.bias = _bias;
            for (size_t i = 0; i < _kernel.size(); ++i)
                _ao.params.kernel[i] = glm::vec4(_kernel[i], 0);
            EX_TRY(vertices(3));
            end();
            sample(_raw);
            begin({_filtered});
            use(_blur);
            _blur.params.inverseProjection = inverseProjection;
            bindings.textures[2] = _raw;
            _blur.params.radius = _radius;
            EX_TRY(vertices(3));
            end();
            sample(_filtered);
            start(false);
            use(_final);
            bindings.textures[2] = _albedo;
            bindings.textures[3] = _raw;
            bindings.textures[4] = _filtered;

            _final.params.view = view;
            _final.params.inverseProjection = inverseProjection;
            _final.params.mode = _mode;
            _final.params.intensity = _intensity;
            _final.params.screenWidth = float(width());
            EX_TRY(vertices(3));

            end();
            return {};
        }
        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(390, 210), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev 46: SSAO depth reconstruction");
            const char* views[] = {"SSAO on",          "SSAO off",        "Raw AO",
                                   "Blurred AO",       "Split: off | on", "Reconstructed position",
                                   "Linear view depth"};
            ImGui::Combo("View", &_mode, views, IM_ARRAYSIZE(views));
            ImGui::SliderFloat("Radius", &_radius, 0.1f, 2.0f);
            ImGui::SliderFloat("Bias", &_bias, 0.0f, 0.15f);
            ImGui::SliderFloat("Intensity", &_intensity, 0.0f, 1.0f);
            ImGui::Checkbox("Animate object", &_animate);
            ImGui::TextUnformatted("WASD/Q,E: move; RMB: look");
            ImGui::End();
            return {};
        }

      private:
        void createKernel()
        {
            std::mt19937 rng(45);
            std::uniform_real_distribution<float> dist(0.0f, 1.0f);
            for (size_t i = 0; i < _kernel.size(); ++i)
            {
                glm::vec3 sample(dist(rng) * 2.0f - 1.0f, dist(rng) * 2.0f - 1.0f, dist(rng));
                sample = glm::normalize(sample) * dist(rng);
                float scale = float(i) / float(_kernel.size() - 1);
                _kernel[i] = sample * (0.1f + 0.9f * scale * scale);
            }
        }
        Result<> drawObject(const glm::vec3& position, const glm::vec3& scale, float angle,
                            const glm::vec3& tint)
        {
            auto m = glm::translate(glm::mat4(1), position);
            m = glm::rotate(m, angle, glm::vec3(0, 1, 0));
            m = glm::scale(m, scale);
            _geometry.params.model = m;
            _geometry.params.tint = tint;
            EX_TRY(indexed(_indexCount));
            return {};
        }
        Result<> drawScene()
        {
            EX_TRY(drawObject({0, -1.15f, 0}, {5, 0.15f, 5}, 0, {0.64f, 0.67f, 0.70f}));
            EX_TRY(drawObject({0, 1.2f, -4.8f}, {5, 2.2f, 0.15f}, 0, {0.48f, 0.53f, 0.61f}));
            EX_TRY(drawObject({-4.8f, 1.2f, 0}, {0.15f, 2.2f, 5}, 0, {0.46f, 0.52f, 0.58f}));
            EX_TRY(
                drawObject({-1.3f, -0.25f, -1.0f}, {0.7f, 0.75f, 0.7f}, _time * 0.4f, {0.85f, 0.43f, 0.17f}));
            EX_TRY(drawObject({1.2f, -0.45f, 0.2f}, {0.55f, 0.55f, 0.55f}, 0.3f, {0.20f, 0.53f, 0.82f}));
            EX_TRY(drawObject({0.0f, -0.7f, 1.8f}, {0.3f, 0.3f, 0.3f}, 0.2f, {0.40f, 0.75f, 0.30f}));
            return {};
        }

        Camera _camera{glm::vec3(6, 5, 9), glm::vec3(0, 1, 0), -123.0f, -24.0f, 4.0f, 0.12f};

        Mesh _meshVao, _screenVao;

        std::array<glm::vec3, 32> _kernel{};
        uint32_t _indexCount{};
        float _time{}, _radius{0.8f}, _bias{0.025f}, _intensity{1.0f};
        int _mode{4};
        bool _animate{true};
    };
} // namespace Eugenix::Vulkan::Tutorial
