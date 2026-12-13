#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{
    namespace LearnParallaxMappingData
    {
        struct Vertex
        {
            glm::vec3 position;
            glm::vec3 normal;
            glm::vec2 uv;
            glm::vec3 tangent;
            float handedness;
        };
    } // namespace LearnParallaxMappingData

    class LearnOpenGLParallaxMappingApp final : public RasterLesson
    {
      public:
        LearnOpenGLParallaxMappingApp(const char* title, int frames) : RasterLesson(title, frames)
        {
            _config.vulkan.demoteToHelper = true;
        }

      private:
        struct alignas(16) ProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 cameraPosition{};
            alignas(16) glm::vec3 lightPosition{};
            alignas(16) float normalStrength{};
            alignas(16) float heightScale{};
            alignas(16) int parallaxMode{};
            alignas(16) int layerCount{};
            alignas(16) float screenWidth{};
            alignas(16) int viewMode{};
            alignas(16) int showPattern{};
        };
        Pass<ProgramParams> _program{{"ParallaxMapping.vert", "ParallaxMapping.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(createGeometry());
            EX_TRY(createNormalMap());
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_animateLight)
            {
                _time += deltaTime;
            }
        }

        Result<> drawSample() override
        {

            if (width() <= 0 || height() <= 0)
            {
                return {};
            }
            auto model = glm::rotate(glm::mat4(1.0f), glm::radians(_rotation), glm::vec3(0.0f, 1.0f, 0.0f));
            model = glm::scale(model, glm::vec3(1.3f, 1.0f, 1.0f));
            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();
            const auto light =
                _lightPosition + glm::vec3(_animateLight ? 1.5f * std::sin(_time) : 0.0f, 0.0f, 0.0f);

            clearColor(0.025f, 0.035f, 0.055f, 1.0f);
            start();

            bindings.textures[0] = _normalMap;
            use(_program);
            _program.params.model = model;
            _program.params.viewProjection = viewProjection;

            _program.params.cameraPosition = _camera.getCameraPosition();
            _program.params.lightPosition = light;
            _program.params.normalStrength = _normalStrength;
            _program.params.heightScale = _heightScale;
            _program.params.parallaxMode = _parallaxMode;
            _program.params.layerCount = _layerCount;
            _program.params.screenWidth = float(width());
            _program.params.viewMode = _viewMode;
            _program.params.showPattern = _showPattern;
            select(_array);
            EX_TRY(vertices(6));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(450.0f, 300.0f), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Parallax Mapping");
            ImGui::PushItemWidth(200.0f);
            const char* modes[] = {"Split: no parallax | parallax", "Flat normal", "Normal map",
                                   "Tangent-space normal", "World-space normal"};
            ImGui::Combo("View", &_viewMode, modes, IM_ARRAYSIZE(modes));
            const char* parallaxModes[] = {"Off", "Basic", "Steep", "Occlusion"};
            ImGui::Combo("Parallax", &_parallaxMode, parallaxModes, IM_ARRAYSIZE(parallaxModes));
            ImGui::SliderFloat("Height scale", &_heightScale, 0.0f, 0.15f, "%.3f");
            ImGui::SliderInt("Layers", &_layerCount, 8, 64);
            ImGui::SliderFloat("Normal strength", &_normalStrength, 0.0f, 2.0f, "%.2f");
            ImGui::SliderFloat("Surface rotation", &_rotation, -60.0f, 60.0f, "%.1f deg");
            ImGui::SliderFloat3("Light position", &_lightPosition.x, -4.0f, 4.0f);
            ImGui::Checkbox("Show color pattern", &_showPattern);
            ImGui::Checkbox("Animate light", &_animateLight);
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::PopItemWidth();
            ImGui::End();
            return {};
        }

      private:
        Result<> createGeometry()
        {

            using LearnParallaxMappingData::Vertex;
            const std::array<glm::vec3, 4> p = {{{-2, -2, 0}, {2, -2, 0}, {2, 2, 0}, {-2, 2, 0}}};
            const std::array<glm::vec2, 4> uv = {{{0, 0}, {1, 0}, {1, 1}, {0, 1}}};
            const std::array<int, 6> indices = {{0, 1, 2, 0, 2, 3}};
            std::vector<Vertex> vertices;
            for (size_t i = 0; i < indices.size(); i += 3)
            {
                const int a = indices[i], b = indices[i + 1], c = indices[i + 2];
                const auto edge1 = p[b] - p[a];
                const auto edge2 = p[c] - p[a];
                const auto duv1 = uv[b] - uv[a];
                const auto duv2 = uv[c] - uv[a];
                const float inverseDeterminant = 1.0f / (duv1.x * duv2.y - duv1.y * duv2.x);
                const auto tangent = glm::normalize((edge1 * duv2.y - edge2 * duv1.y) * inverseDeterminant);
                const auto bitangent = (edge2 * duv1.x - edge1 * duv2.x) * inverseDeterminant;
                const glm::vec3 normal(0, 0, 1);
                const float sign = glm::dot(glm::cross(normal, tangent), bitangent) < 0.0f ? -1.0f : 1.0f;
                for (int j = 0; j < 3; ++j)
                {
                    const int index = indices[i + j];
                    vertices.push_back({p[index], normal, uv[index], tangent, sign});
                }
            }

            EX_ASSIGN(_vertices, upload(vertices));

            EX_TRY(_array.vertices(0, _vertices, sizeof(Vertex)));
            _array.attribute(0, 3, offsetof(Vertex, position));
            _array.attribute(1, 3, offsetof(Vertex, normal));
            _array.attribute(2, 2, offsetof(Vertex, uv));
            _array.attribute(3, 3, offsetof(Vertex, tangent));
            _array.attribute(4, 1, offsetof(Vertex, handedness));
            return {};
        }

        Result<> createNormalMap()
        {

            constexpr int size = 256;
            std::vector<uint8_t> pixels(size * size * 4);
            auto height = [](float u, float v)
            {
                constexpr float tau = 6.28318530718f;
                return 0.018f * (std::cos(tau * 4.0f * u) + std::cos(tau * 4.0f * v)) +
                       0.003f * std::sin(tau * 20.0f * u) * std::sin(tau * 16.0f * v);
            };
            const float step = 1.0f / size;
            for (int y = 0; y < size; ++y)
            {
                for (int x = 0; x < size; ++x)
                {
                    const float u = (float(x) + 0.5f) * step;
                    const float v = (float(y) + 0.5f) * step;
                    const float du = (height(u + step, v) - height(u - step, v)) / (2.0f * step);
                    const float dv = (height(u, v + step) - height(u, v - step)) / (2.0f * step);
                    const auto normal = glm::normalize(glm::vec3(-du, -dv, 1.0f));
                    const size_t index = size_t(y * size + x) * 4;
                    for (int channel = 0; channel < 3; ++channel)
                    {
                        const float value = std::clamp(normal[channel] * 0.5f + 0.5f, 0.0f, 1.0f);
                        pixels[index + channel] = static_cast<uint8_t>(value * 255.0f + 0.5f);
                    }

                    const float normalizedHeight = std::clamp((height(u, v) + 0.039f) / 0.078f, 0.0f, 1.0f);
                    pixels[index + 3] = static_cast<uint8_t>((1.0f - normalizedHeight) * 255.0f + 0.5f);
                }
            }
            EX_ASSIGN(_normalMap,
                      this->pixels(size, size, VK_FORMAT_R8G8B8A8_UNORM, pixels.data(), pixels.size(), true));
            _normalMap->repeat = true;
            return {};
        }

        Camera _camera{glm::vec3(0.0f, 0.0f, 7.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, 0.0f, 4.0f, 0.12f};
        Buffer* _vertices{};
        Mesh _array;

        Texture* _normalMap{};
        glm::vec3 _lightPosition{-1.5f, 1.5f, 3.0f};
        float _normalStrength{1.0f};
        float _heightScale{0.06f};
        int _parallaxMode{3};
        int _layerCount{32};
        float _rotation{15.0f};
        float _time{};
        int _viewMode{};
        bool _showPattern{true};
        bool _animateLight{true};
    };
} // namespace Eugenix::Vulkan::Tutorial
