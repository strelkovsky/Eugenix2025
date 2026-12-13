#pragma once
#include "Tutorials/RasterLesson.h"
#include <random>
namespace Eugenix::Vulkan::Tutorial
{

    class OGLDevDeferred35App final : public RasterLesson
    {
      public:
        OGLDevDeferred35App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) GeometryProgramParams
        {
            alignas(16) glm::mat4 world{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 tint{};
        };
        Pass<GeometryProgramParams> _geometryProgram{
            {"DeferredShading_geometryProgram.vert", "DeferredShading_geometryProgram.frag"}};
        struct alignas(16) DisplayProgramParams
        {
            alignas(16) int viewMode{};
        };
        Pass<DisplayProgramParams> _displayProgram{
            {"DeferredShading_displayProgram.vert", "DeferredShading_displayProgram.frag"}};
        Texture *_position{}, *_normal{}, *_albedo{}, *_uv{};
        Result<> resizeSample() override
        {

            EX_ASSIGN(_position, texture(extent));
            EX_ASSIGN(_normal, texture(extent));
            EX_ASSIGN(_albedo, texture(extent, VK_FORMAT_R8G8B8A8_UNORM));
            EX_ASSIGN(_uv, texture(extent, VK_FORMAT_R16G16_SFLOAT));
            for (auto target : {_position, _normal, _albedo, _uv})
                target->nearest = true;
            return {};
        }

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(createGeometry());
            EX_TRY(createCheckerTexture());
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_rotate)
                _angle += deltaTime * 0.45f;
        }

        Result<> drawSample() override
        {

            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();

            begin({_position, _albedo, _normal, _uv}, depth);

            clearColor(0, 0, 0, 0);

            use(_geometryProgram);
            _geometryProgram.params.viewProjection = viewProjection;

            bindings.textures[0] = _checkerTexture;
            select(_meshVao);

            EX_TRY(drawCube(glm::vec3(0, -1.35f, 0), glm::vec3(4.0f, 0.12f, 3.2f), 0.0f,
                            glm::vec3(0.52f, 0.65f, 0.47f)));
            EX_TRY(drawCube(glm::vec3(-1.3f, -0.2f, 0), glm::vec3(0.85f), _angle,
                            glm::vec3(0.35f, 0.65f, 0.90f)));
            EX_TRY(drawCube(glm::vec3(1.25f, -0.4f, -1.0f), glm::vec3(0.65f, 1.0f, 0.65f), -_angle * 0.7f,
                            glm::vec3(0.95f, 0.52f, 0.25f)));
            EX_TRY(drawCube(glm::vec3(0.3f, -0.65f, 1.3f), glm::vec3(0.55f), _angle * 0.5f,
                            glm::vec3(0.72f, 0.40f, 0.78f)));

            clearColor(0.055f, 0.07f, 0.10f, 1.0f);

            use(_displayProgram);

            _displayProgram.params.viewMode = _viewMode;
            end();
            sample(_position);
            sample(_normal);
            sample(_albedo);
            sample(_uv);
            bindings.textures = {_position, _albedo, _normal, _uv};
            start(false);
            select(_screenVao);
            EX_TRY(vertices(3));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(390, 180), ImGuiCond_Appearing);
            for (int key = 0; key < 5; ++key)
                if (ImGui::IsKeyPressed(ImGuiKey(ImGuiKey_1 + key), false))
                    _viewMode = key;
            ImGui::Begin("OGLDev 35: G-buffer");
            const char* views[] = {"All four", "World position", "Albedo", "World normal", "UV"};
            ImGui::SetNextItemWidth(160);
            ImGui::Combo("View", &_viewMode, views, IM_ARRAYSIZE(views));
            ImGui::Checkbox("Rotate cubes", &_rotate);
            ImGui::TextUnformatted("Top: position | albedo");
            ImGui::TextUnformatted("Bottom: normal | UV");
            ImGui::TextUnformatted("1-5: select view; WASD/Q,E: move; RMB: look.");
            ImGui::End();
            return {};
        }

      private:
        Result<> drawCube(const glm::vec3& position, const glm::vec3& scale, float angle,
                          const glm::vec3& tint)
        {
            auto world = glm::translate(glm::mat4(1.0f), position);
            world = glm::rotate(world, angle, glm::vec3(0, 1, 0));
            world = glm::scale(world, scale);
            _geometryProgram.params.world = world;
            _geometryProgram.params.tint = tint;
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
                const auto n = normals[face], u = tangents[face], v = glm::cross(n, u);
                const std::array<glm::vec3, 4> corners = {n - u - v, n + u - v, n + u + v, n - u + v};
                const auto first = static_cast<uint32_t>(vertices.size());
                for (size_t i = 0; i < corners.size(); ++i)
                    vertices.push_back({corners[i], n, uvs[i]});
                indices.insert(indices.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
            }
            _indexCount = static_cast<uint32_t>(indices.size());
            EX_ASSIGN(_vertexBuffer, upload(vertices));
            EX_ASSIGN(_indexBuffer, upload(indices));
            EX_TRY(_meshVao.vertices(0, _vertexBuffer, sizeof(Vertex)));
            _meshVao.indices = _indexBuffer;
            _meshVao.attribute(0, 3, offsetof(Vertex, position));
            _meshVao.attribute(1, 3, offsetof(Vertex, normal));
            _meshVao.attribute(2, 2, offsetof(Vertex, uv));
            return {};
        }

        Result<> createCheckerTexture()
        {
            constexpr int size = 64;
            std::vector<uint8_t> image(size * size * 4);
            for (int y = 0; y < size; ++y)
                for (int x = 0; x < size; ++x)
                {
                    const uint8_t c = ((x / 8 + y / 8) % 2) ? 215 : 105;
                    auto* pixel = image.data() + (y * size + x) * 4;
                    pixel[0] = pixel[1] = pixel[2] = c;
                    pixel[3] = 255;
                }

            EX_ASSIGN(_checkerTexture,
                      pixels(size, size, VK_FORMAT_R8G8B8A8_UNORM, image.data(), image.size()));
            _checkerTexture->repeat = true;
            return {};
        }

        Camera _camera{glm::vec3(0, 3.5f, 9.0f), glm::vec3(0, 1, 0), -90.0f, -20.0f, 4.0f, 0.12f};

        Buffer *_vertexBuffer{}, *_indexBuffer{};
        Mesh _meshVao, _screenVao;
        Texture* _checkerTexture{};

        uint32_t _indexCount{};
        float _angle{0.35f};
        int _viewMode{};
        bool _rotate{true};
    };
} // namespace Eugenix::Vulkan::Tutorial
