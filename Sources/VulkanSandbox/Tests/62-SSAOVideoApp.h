#pragma once
#include "Tutorials/RasterLesson.h"
#include <random>
namespace Eugenix::Vulkan::Tutorial
{

    class OGLDevSSAOVideo62App final : public RasterLesson
    {
      public:
        OGLDevSSAOVideo62App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) GeometryParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 view{};
            alignas(16) glm::mat4 projection{};
            alignas(16) glm::vec3 tint{};
        };
        Pass<GeometryParams> _geometry{{"SSAOVideo_geometry.vert", "SSAOVideo_geometry.frag"}};
        struct alignas(16) AoParams
        {
            alignas(16) glm::mat4 projection{};
            alignas(16) glm::mat4 inverseProjection{};
            alignas(16) glm::vec4 kernel[64]{};
            alignas(16) float radius{};
            alignas(16) float bias{};
            alignas(16) float distanceScale{};
            alignas(16) float occlusionScale{};
        };
        Pass<AoParams> _ao{{"SSAOVideo_ao.vert", "SSAOVideo_ao.frag"}};
        struct alignas(16) BlurParams
        {
            alignas(16) glm::mat4 inverseProjection{};
            alignas(16) float radius{};
        };
        Pass<BlurParams> _blur{{"SSAOVideo_blur.vert", "SSAOVideo_blur.frag"}};
        struct alignas(16) FinalParams
        {
            alignas(16) glm::mat4 view{};
            alignas(16) int displayMode{};
            alignas(16) float intensity{};
            alignas(16) float screenWidth{};
        };
        Pass<FinalParams> _final{{"SSAOVideo_final.vert", "SSAOVideo_final.frag"}};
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

            EX_TRY(createGeometry());
            EX_TRY(createKernelAndNoise());
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_animate)
            {
                _time += deltaTime;
            }
        }

        Result<> drawSample() override
        {

            const auto view = _camera.CalculateViewMatrix();
            const auto projection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f);
            const auto inverseProjection = glm::inverse(projection);

            begin({_normal, _albedo}, _position);

            clearColor(0.0f, 0.0f, 0.0f, 0.0f);

            use(_geometry);
            _geometry.params.view = view;
            _geometry.params.projection = projection;
            select(_meshArray);
            EX_TRY(drawScene());
            end();
            sample(_position);
            sample(_normal);
            sample(_albedo);

            select(_screenArray);
            bindings.textures[0] = _position;
            bindings.textures[1] = _normal;
            bindings.textures[2] = _noise;
            begin({_raw});
            use(_ao);

            _ao.params.projection = projection;
            _ao.params.inverseProjection = inverseProjection;
            _ao.params.radius = _radius;
            _ao.params.bias = _bias;
            _ao.params.distanceScale = _distanceScale;
            _ao.params.occlusionScale = _occlusionScale;
            EX_TRY(vertices(3));

            end();
            sample(_raw);
            begin({_filtered});
            use(_blur);

            _blur.params.inverseProjection = inverseProjection;
            _blur.params.radius = _radius;
            bindings.textures[2] = _raw;

            EX_TRY(vertices(3));

            end();
            sample(_filtered);
            start(false);
            use(_final);
            bindings.textures[2] = _albedo;
            bindings.textures[3] = _raw;
            bindings.textures[4] = _filtered;

            _final.params.view = view;
            _final.params.displayMode = _displayMode;
            _final.params.intensity = _intensity;
            _final.params.screenWidth = float(width());
            EX_TRY(vertices(3));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(410.0f, 245.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 62: SSAO");
            const char* modes[] = {"SSAO on", "SSAO off", "Raw AO", "Filtered AO", "Split: off | on"};
            ImGui::SetNextItemWidth(160.0f);
            ImGui::Combo("View", &_displayMode, modes, IM_ARRAYSIZE(modes));
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderFloat("Radius", &_radius, 0.1f, 3.0f);
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderFloat("Depth bias", &_bias, 0.0f, 0.25f);
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderFloat("Distance scale", &_distanceScale, 0.1f, 3.0f);
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderFloat("Occlusion scale", &_occlusionScale, 0.1f, 8.0f);
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderFloat("Intensity", &_intensity, 0.0f, 1.0f);
            ImGui::Checkbox("Animate object", &_animate);
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
            return {};
        }

      private:
        Result<> createKernelAndNoise()
        {

            std::mt19937 random(62);
            std::uniform_real_distribution<float> distribution(0.0f, 1.0f);
            use(_ao);
            for (int i = 0; i < 64; ++i)
            {
                glm::vec3 sample(distribution(random) * 2.0f - 1.0f, distribution(random) * 2.0f - 1.0f,
                                 distribution(random));
                if (glm::dot(sample, sample) < 0.000001f)
                {
                    sample = glm::vec3(0.0f, 0.0f, 1.0f);
                }
                const float scale = float(i) / 63.0f;
                sample = glm::normalize(sample) * distribution(random) * (0.1f + 0.9f * scale * scale);
                _ao.params.kernel[i] = glm::vec4(sample, 0);
            }
            std::array<uint8_t, 64> image{};
            for (int i = 0; i < 16; ++i)
            {
                const float angle = distribution(random) * 6.28318530718f;
                auto* pixel = image.data() + i * 4;
                pixel[0] = static_cast<uint8_t>((std::cos(angle) * 0.5f + 0.5f) * 255.0f);
                pixel[1] = static_cast<uint8_t>((std::sin(angle) * 0.5f + 0.5f) * 255.0f);
                pixel[2] = 0;
                pixel[3] = 255;
            }

            EX_ASSIGN(_noise, pixels(4, 4, VK_FORMAT_R8G8B8A8_UNORM, image.data(), image.size()));
            _noise->repeat = true;
            _noise->nearest = true;
            return {};
        }

        Result<> drawObject(const glm::vec3& position, const glm::vec3& scale, float angle,
                            const glm::vec3& tint)
        {
            auto model = glm::translate(glm::mat4(1.0f), position);
            model = glm::rotate(model, angle, glm::vec3(0.0f, 1.0f, 0.0f));
            model = glm::scale(model, scale);
            _geometry.params.model = model;
            _geometry.params.tint = tint;
            EX_TRY(indexed(_indexCount));
            return {};
        }

        Result<> drawScene()
        {
            EX_TRY(drawObject({0.0f, -1.15f, 0.0f}, {5.0f, 0.15f, 5.0f}, 0.0f, {0.64f, 0.67f, 0.70f}));
            EX_TRY(drawObject({0.0f, 1.2f, -4.8f}, {5.0f, 2.2f, 0.15f}, 0.0f, {0.48f, 0.53f, 0.61f}));
            EX_TRY(drawObject({-4.8f, 1.2f, 0.0f}, {0.15f, 2.2f, 5.0f}, 0.0f, {0.46f, 0.52f, 0.58f}));
            EX_TRY(
                drawObject({-1.3f, -0.25f, -1.0f}, {0.7f, 0.75f, 0.7f}, _time * 0.4f, {0.85f, 0.43f, 0.17f}));
            EX_TRY(drawObject({1.2f, -0.45f, 0.2f}, {0.55f, 0.55f, 0.55f}, 0.3f, {0.20f, 0.53f, 0.82f}));
            EX_TRY(drawObject({0.0f, -0.7f, 1.8f}, {0.3f, 0.3f, 0.3f}, 0.2f, {0.40f, 0.75f, 0.30f}));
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
            return {};
        }

        Camera _camera{
            glm::vec3(6.0f, 5.0f, 9.0f), glm::vec3(0.0f, 1.0f, 0.0f), -123.0f, -24.0f, 4.0f, 0.12f};

        Buffer* _vertices{};
        Buffer* _indices{};
        Mesh _meshArray;
        Mesh _screenArray;
        Texture* _noise{};

        uint32_t _indexCount{};
        float _time{};
        float _radius{1.5f};
        float _bias{0.025f};
        float _distanceScale{0.8f};
        float _occlusionScale{4.0f};
        float _intensity{1.0f};
        int _displayMode{4};
        bool _animate{true};
    };
} // namespace Eugenix::Vulkan::Tutorial
