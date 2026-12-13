#pragma once
#include "Tutorials/RasterLesson.h"
#include <random>
namespace Eugenix::Vulkan::Tutorial
{

    class OGLDevDeferred37App final : public RasterLesson
    {
      public:
        OGLDevDeferred37App(const char* title, int frames) : RasterLesson(title, frames)
        {
            _directionalProgram.program.blend = Blend::Add;
            _directionalProgram.program.useDepth = false;
            _pointProgram.program.blend = Blend::Add;
            _pointProgram.program.useDepth = false;
            _pointProgram.program.cull = VK_CULL_MODE_FRONT_BIT;
            _config.vulkan.features.depthClamp = true;
            _stencilProgram.program.stencil = Stencil::Volume;
            _stencilProgram.program.depthWrite = false;
            _pointProgram.program.stencil = Stencil::Inside;
            _config.vulkan.demoteToHelper = true;
        }

      private:
        struct alignas(16) GeometryProgramParams
        {
            alignas(16) glm::mat4 world{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 tint{};
        };
        Pass<GeometryProgramParams> _geometryProgram{
            {"DeferredStencil_geometryProgram.vert", "DeferredStencil_geometryProgram.frag"}};
        struct alignas(16) DirectionalProgramParams
        {
            alignas(16) glm::vec2 screenSize{};
            alignas(16) glm::vec3 eyePosition{};
        };
        Pass<DirectionalProgramParams> _directionalProgram{
            {"DeferredStencil_directionalProgram.vert", "DeferredStencil_directionalProgram.frag"}};
        struct alignas(16) PointProgramParams
        {
            alignas(16) glm::mat4 transform{};
            alignas(16) glm::vec2 screenSize{};
            alignas(16) glm::vec3 eyePosition{};
            alignas(16) glm::vec3 lightPosition{};
            alignas(16) glm::vec3 lightColor{};
            alignas(16) float intensity{};
        };
        Pass<PointProgramParams> _pointProgram{
            {"DeferredStencil_pointProgram.vert", "DeferredStencil_pointProgram.frag"}};
        struct alignas(16) StencilProgramParams
        {
            alignas(16) glm::mat4 transform{};
        };
        Pass<StencilProgramParams> _stencilProgram{
            {"DeferredStencil_stencilProgram.vert", "DeferredStencil_stencilProgram.frag"}};
        struct alignas(16) PresentProgramParams
        {
            int unused{};
        };
        Pass<PresentProgramParams> _presentProgram{
            {"DeferredStencil_presentProgram.vert", "DeferredStencil_presentProgram.frag"}};
        Texture *_position{}, *_normal{}, *_albedo{}, *_uv{};
        Result<> resizeSample() override
        {

            EX_ASSIGN(_position, texture(extent));
            EX_ASSIGN(_normal, texture(extent));
            EX_ASSIGN(_albedo, texture(extent, VK_FORMAT_R8G8B8A8_UNORM));
            EX_ASSIGN(_uv, texture(extent, VK_FORMAT_R16G16_SFLOAT));
            EX_ASSIGN(_lighting, texture(extent));
            for (auto target : {_position, _normal, _albedo, _uv, _lighting})
                target->nearest = true;
            return {};
        }
        Texture* _lighting{};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(createGeometry());
            EX_TRY(createCheckerTexture());
            EX_TRY(createSphere());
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

            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();
            begin({_position, _albedo, _normal, _uv}, depth);

            clearColor(0, 0, 0, 0);
            use(_geometryProgram);
            _geometryProgram.params.viewProjection = viewProjection;
            bindings.textures[0] = _checkerTexture;
            select(_meshVao);
            const float angle = _time * 0.35f;
            EX_TRY(drawCube({0, -1.35f, 0}, {4.0f, 0.12f, 3.2f}, 0, {0.52f, 0.65f, 0.47f}));
            EX_TRY(drawCube({-1.3f, -0.2f, 0}, {0.85f, 0.85f, 0.85f}, angle, {0.35f, 0.65f, 0.90f}));
            EX_TRY(drawCube({1.25f, -0.4f, -1.0f}, {0.65f, 1.0f, 0.65f}, -angle, {0.95f, 0.52f, 0.25f}));
            EX_TRY(
                drawCube({0.3f, -0.65f, 1.3f}, {0.55f, 0.55f, 0.55f}, angle * 0.5f, {0.72f, 0.40f, 0.78f}));

            clearColor(0, 0, 0, 0);
            end();
            sample(_position);
            sample(_normal);
            sample(_albedo);
            sample(_uv);
            bindings.textures = {_position, _albedo, _normal, _uv};
            begin({_lighting}, depth, false, nullptr, 0, true);

            if (_directional)
            {
                use(_directionalProgram);
                setCommon(_directionalProgram);
                select(_screenVao);
                EX_TRY(vertices(3));
            }
            if (_points)
            {
                select(_sphereVao);
                const std::array<glm::vec3, 3> positions = {
                    {{-2.0f, 1.1f, 1.0f}, {2.1f, 1.0f, 0.4f}, {0.0f, 1.6f, -2.0f}}};
                const std::array<glm::vec3, 3> colors = {
                    {{1.0f, 0.14f, 0.08f}, {0.08f, 0.35f, 1.0f}, {0.15f, 1.0f, 0.25f}}};

                for (size_t i = 0; i < positions.size(); ++i)
                {
                    glm::vec3 p = positions[i];
                    p.x += 0.4f * std::sin(_time + float(i) * 2.0f);
                    constexpr float intensity = 1.5f, threshold = 0.06f, linear = 0.35f, quadratic = 0.44f;
                    const float maxColor = std::max(colors[i].x, std::max(colors[i].y, colors[i].z));
                    const float radius =
                        (-linear + std::sqrt(linear * linear -
                                             4.0f * quadratic * (1.0f - maxColor * intensity / threshold))) /
                        (2.0f * quadratic);
                    const auto model = glm::scale(glm::translate(glm::mat4(1), p), glm::vec3(radius));
                    const auto transform = viewProjection * model;

                    clearAttachment(0, {}, extent, VK_IMAGE_ASPECT_STENCIL_BIT);

                    use(_stencilProgram);
                    _stencilProgram.params.transform = transform;
                    EX_TRY(indexed(_sphereIndexCount));

                    use(_pointProgram);
                    setCommon(_pointProgram);
                    _pointProgram.params.transform = transform;
                    _pointProgram.params.lightPosition = p;
                    _pointProgram.params.lightColor = colors[i];
                    _pointProgram.params.intensity = intensity;
                    EX_TRY(indexed(_sphereIndexCount));
                }
            }

            end();
            sample(_lighting);
            start(false);
            use(_presentProgram);
            bindings.textures[0] = _lighting;
            select(_screenVao);
            EX_TRY(vertices(3));

            end();
            return {};
        }
        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev 37: stencil light volumes");
            ImGui::Checkbox("Directional light", &_directional);
            ImGui::Checkbox("Point lights", &_points);
            ImGui::Checkbox("Animate", &_animate);
            if (ImGui::Button("Camera inside red light"))
                _camera =
                    Camera(glm::vec3(-2.0f, 1.1f, 1.0f), glm::vec3(0, 1, 0), -90.0f, -10.0f, 4.0f, 0.12f);
            ImGui::SameLine();
            if (ImGui::Button("Reset camera"))
                _camera = Camera(glm::vec3(0, 3.5f, 9.0f), glm::vec3(0, 1, 0), -90.0f, -20.0f, 4.0f, 0.12f);
            ImGui::TextUnformatted("WASD/Q,E: move; RMB: look");
            ImGui::TextUnformatted("Stencil restricts each point light to its volume.");
            ImGui::End();
            return {};
        }

      private:
        void setCommon(auto& program)
        {

            program.params.screenSize = glm::vec2(float(width()), float(height()));
            program.params.eyePosition = _camera.getCameraPosition();
        }
        Result<> createSphere()
        {

            constexpr int rings = 24, segments = 32;
            constexpr float pi = 3.14159265358979323846f;
            std::vector<glm::vec3> vertices;
            std::vector<uint32_t> indices;
            for (int y = 0; y <= rings; ++y)
            {
                const float theta = pi * float(y) / float(rings);
                for (int x = 0; x <= segments; ++x)
                {
                    const float phi = 2.0f * pi * float(x) / float(segments);
                    vertices.emplace_back(std::sin(theta) * std::cos(phi), std::cos(theta),
                                          std::sin(theta) * std::sin(phi));
                }
            }
            for (int y = 0; y < rings; ++y)
                for (int x = 0; x < segments; ++x)
                {
                    const uint32_t a = uint32_t(y * (segments + 1) + x), b = a + segments + 1;
                    indices.insert(indices.end(), {a, a + 1, b, a + 1, b + 1, b});
                }
            _sphereIndexCount = static_cast<uint32_t>(indices.size());
            EX_ASSIGN(_sphereVertices, upload(vertices));
            EX_ASSIGN(_sphereIndices, upload(indices));
            EX_TRY(_sphereVao.vertices(0, _sphereVertices, sizeof(glm::vec3)));
            _sphereVao.indices = _sphereIndices;
            _sphereVao.attribute(0, 3, 0);
            return {};
        }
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

        Buffer *_vertexBuffer{}, *_indexBuffer{}, *_sphereVertices{}, *_sphereIndices{};
        Mesh _meshVao, _screenVao, _sphereVao;
        Texture* _checkerTexture{};

        uint32_t _indexCount{}, _sphereIndexCount{};
        float _time{0.35f};
        bool _animate{true}, _directional{true}, _points{true};
    };
} // namespace Eugenix::Vulkan::Tutorial
