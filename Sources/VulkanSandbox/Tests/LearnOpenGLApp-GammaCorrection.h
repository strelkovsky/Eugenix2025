#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{

    class LearnOpenGLGammaCorrectionApp final : public RasterLesson
    {
      public:
        LearnOpenGLGammaCorrectionApp(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) ProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) float lightIntensity{};
            alignas(16) float screenWidth{};
            alignas(16) int attenuationMode{};
            alignas(16) int viewMode{};
            alignas(16) int errorMode{};
            alignas(16) int unlit{};
        };
        Pass<ProgramParams> _program{{"GammaCorrection.vert", "GammaCorrection.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(createGeometry());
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

            if (width() <= 0 || height() <= 0)
            {
                return {};
            }
            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();

            encodedOutput = true;

            clearColor(0.025f, 0.035f, 0.055f, 1.0f);
            start();
            use(_program);
            _program.params.viewProjection = viewProjection;

            _program.params.screenWidth = float(width());
            _program.params.lightIntensity = _lightIntensity;
            _program.params.attenuationMode = _attenuationMode;
            _program.params.viewMode = _viewMode;
            _program.params.errorMode = _errorMode;
            bindings.textures[0] = _srgbTexture;
            bindings.textures[1] = _rawTexture;
            select(_meshArray);
            EX_TRY(drawObject({0.0f, -0.05f, 0.0f}, {6.0f, 0.05f, 6.0f}, false));
            for (float x : {-3.0f, -1.0f, 1.0f, 3.0f})
            {
                EX_TRY(drawObject({x, 0.7f, 0.0f}, {0.07f, 0.07f, 0.07f}, true));
            }

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(485.0f, 285.0f), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Gamma Correction");
            ImGui::PushItemWidth(220.0f);
            const char* views[] = {"Split: incorrect | correct", "Correct", "Incorrect", "Difference x3"};
            const char* errors[] = {"No decode or output encode", "No texture decode", "No output encoding",
                                    "Double output encoding"};
            const char* attenuation[] = {"1 / (1 + distance^2)", "1 / (1 + distance)"};
            ImGui::Combo("View", &_viewMode, views, IM_ARRAYSIZE(views));
            ImGui::Combo("Incorrect pipeline", &_errorMode, errors, IM_ARRAYSIZE(errors));
            ImGui::Combo("Attenuation", &_attenuationMode, attenuation, IM_ARRAYSIZE(attenuation));
            ImGui::SliderFloat("Light intensity", &_lightIntensity, 0.0f, 3.0f, "%.2f");
            ImGui::TextUnformatted("Correct: sRGB decode -> linear light -> sRGB output.");
            ImGui::TextUnformatted("Linear 0.5 encodes to about 0.735 sRGB.");
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::PopItemWidth();
            ImGui::End();
            return {};
        }

      private:
        Result<> createTextures()
        {

            constexpr int size = 256;
            constexpr float pi = 3.14159265358979323846f;
            std::vector<uint8_t> image(size * size * 4);
            for (int y = 0; y < size; ++y)
            {
                for (int x = 0; x < size; ++x)
                {
                    const float u = (float(x) + 0.5f) / size;
                    const float v = (float(y) + 0.5f) / size;
                    const float grain =
                        0.92f + 0.08f * std::sin(2.0f * pi * (v * 14.0f + 0.12f * std::sin(u * 15.0f)));
                    const bool seam = x < 3 || y < 3;
                    const bool dark = ((x / 64) + (y / 64)) % 2 == 0;
                    const float level = (seam ? 0.18f : (dark ? 0.46f : 0.72f)) * grain;
                    const glm::vec3 encoded = glm::vec3(level, level * 0.82f, level * 0.64f);
                    auto* pixel = image.data() + (y * size + x) * 4;
                    pixel[0] = static_cast<uint8_t>(std::clamp(encoded.r, 0.0f, 1.0f) * 255.0f);
                    pixel[1] = static_cast<uint8_t>(std::clamp(encoded.g, 0.0f, 1.0f) * 255.0f);
                    pixel[2] = static_cast<uint8_t>(std::clamp(encoded.b, 0.0f, 1.0f) * 255.0f);
                    pixel[3] = 255;
                }
            }

            EX_ASSIGN(_srgbTexture,
                      pixels(size, size, VK_FORMAT_R8G8B8A8_SRGB, image.data(), image.size(), true));
            EX_ASSIGN(_rawTexture,
                      pixels(size, size, VK_FORMAT_R8G8B8A8_UNORM, image.data(), image.size(), true));
            _srgbTexture->repeat = _rawTexture->repeat = true;
            return {};
        }

        Result<> drawObject(const glm::vec3& position, const glm::vec3& scale, bool unlit)
        {
            auto model = glm::translate(glm::mat4(1.0f), position);
            model = glm::scale(model, scale);
            _program.params.model = model;
            _program.params.unlit = unlit;
            EX_TRY(indexed(_indexCount));
            return {};
        }

        Result<> createGeometry()
        {

            using Vertex = SceneVertex;
            const std::array<glm::vec3, 6> normals = {
                {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}}};
            const std::array<glm::vec3, 6> tangents = {
                {{0, 1, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 1}, {1, 0, 0}, {1, 0, 0}}};
            const std::array<glm::vec2, 4> uvs = {{{0, 0}, {1, 0}, {1, 1}, {0, 1}}};
            std::vector<Vertex> vertices;
            std::vector<uint32_t> indices;
            for (size_t face = 0; face < normals.size(); ++face)
            {
                const auto n = normals[face];
                const auto u = tangents[face];
                const auto v = glm::cross(n, u);
                const std::array<glm::vec3, 4> corners = {n - u - v, n + u - v, n + u + v, n - u + v};
                const auto first = static_cast<uint32_t>(vertices.size());
                for (size_t i = 0; i < corners.size(); ++i)
                {
                    vertices.push_back({corners[i], n, uvs[i]});
                }
                indices.insert(indices.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
            }
            _indexCount = static_cast<uint32_t>(indices.size());

            EX_ASSIGN(_vertices, upload(vertices));

            EX_ASSIGN(_indices, upload(indices));

            EX_TRY(_meshArray.vertices(0, _vertices, sizeof(Vertex)));
            _meshArray.indices = _indices;
            _meshArray.attribute(0, 3, offsetof(Vertex, position));
            _meshArray.attribute(1, 3, offsetof(Vertex, normal));
            _meshArray.attribute(2, 2, offsetof(Vertex, uv));
            return {};
        }

        Camera _camera{glm::vec3(0.0f, 4.5f, 8.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, -28.0f, 4.0f, 0.12f};
        Buffer* _vertices{};
        Buffer* _indices{};
        Mesh _meshArray;

        Texture* _srgbTexture{};
        Texture* _rawTexture{};
        uint32_t _indexCount{};
        float _lightIntensity{1.0f};
        int _attenuationMode{};
        int _viewMode{};
        int _errorMode{};
    };
} // namespace Eugenix::Vulkan::Tutorial
