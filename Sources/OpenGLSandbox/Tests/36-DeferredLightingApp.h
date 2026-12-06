#pragma once

#include "35-DeferredShadingApp.h"

namespace Eugenix::Deferred36
{
    inline constexpr std::string_view lightVertex = R"glsl(
#version 460 core
layout(location = 0) in vec3 position;
uniform mat4 transform;
void main() { gl_Position = transform * vec4(position, 1.0); }
)glsl";
    inline constexpr std::string_view directionalFragment = R"glsl(
#version 460 core
uniform sampler2D positions;
uniform sampler2D albedo;
uniform sampler2D normals;
uniform vec2 screenSize;
uniform vec3 eyePosition;
out vec4 color;
void main() {
    vec2 uv = gl_FragCoord.xy / screenSize;
    vec4 p = texture(positions, uv);
    if (p.a < 0.5) discard;
    vec3 n = normalize(texture(normals, uv).xyz);
    vec3 l = normalize(vec3(0.35, 1.0, 0.45));
    vec3 v = normalize(eyePosition - p.xyz);
    float diffuse = max(dot(n, l), 0.0);
    float specular = diffuse > 0.0 ? pow(max(dot(reflect(-l, n), v), 0.0), 32.0) * 0.2 : 0.0;
    color = vec4(texture(albedo, uv).rgb * (0.10 + 0.30 * diffuse) + vec3(specular), 0.0);
}
)glsl";
    inline constexpr std::string_view pointFragment = R"glsl(
#version 460 core
uniform sampler2D positions;
uniform sampler2D albedo;
uniform sampler2D normals;
uniform vec2 screenSize;
uniform vec3 eyePosition;
uniform vec3 lightPosition;
uniform vec3 lightColor;
uniform float intensity;
out vec4 color;
void main() {
    vec2 uv = gl_FragCoord.xy / screenSize;
    vec4 p = texture(positions, uv);
    if (p.a < 0.5) discard;
    vec3 offset = lightPosition - p.xyz;
    float distanceToLight = length(offset);
    vec3 l = offset / max(distanceToLight, 0.0001);
    vec3 n = normalize(texture(normals, uv).xyz);
    vec3 v = normalize(eyePosition - p.xyz);
    float diffuse = max(dot(n, l), 0.0);
    float specular = diffuse > 0.0 ? pow(max(dot(reflect(-l, n), v), 0.0), 32.0) * 0.3 : 0.0;
    float attenuation = 1.0 + 0.35 * distanceToLight + 0.44 * distanceToLight * distanceToLight;
    color = vec4((texture(albedo, uv).rgb * diffuse + vec3(specular)) * lightColor * intensity / attenuation, 0.0);
}
)glsl";
}

namespace Eugenix
{
    class OGLDevDeferred36App final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _geometryProgram = MakeShaderProgram(Deferred35::geometryVertex, Deferred35::geometryFragment);
            _directionalProgram = MakeShaderProgram(Deferred35::displayVertex, Deferred36::directionalFragment);
            _pointProgram = MakeShaderProgram(Deferred36::lightVertex, Deferred36::pointFragment);
            createGeometry(); createCheckerTexture(); createSphere();
            _screenVao.Create(); _gBuffer.Resize(width(), height());
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }
        void onUpdate(float dt) override
        {
            _camera.keyControl(getKeys(), dt);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_animate) _time += dt;
        }
        void onResize() override { _resizePending = true; }
        void onRender() override
        {
            using namespace Render;
            if (_resizePending) { _gBuffer.Resize(width(), height()); _resizePending = false; }
            const auto viewProjection = glm::perspective(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) * _camera.CalculateViewMatrix();
            _gBuffer.BindForGeometry();
            OpenGL::Commands::Viewport(0, 0, width(), height());
            glDisable(GL_BLEND); glDisable(GL_CULL_FACE); glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE);
            glClearColor(0, 0, 0, 0); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            _geometryProgram.Bind(); _geometryProgram.SetUniform("viewProjection", viewProjection);
            _geometryProgram.SetUniform("albedoTexture", 0); _checkerTexture.Bind(0); _meshVao.Bind();
            const float angle = _time * 0.35f;
            drawCube({0, -1.35f, 0}, {4.0f, 0.12f, 3.2f}, 0, {0.52f, 0.65f, 0.47f});
            drawCube({-1.3f, -0.2f, 0}, {0.85f, 0.85f, 0.85f}, angle, {0.35f, 0.65f, 0.90f});
            drawCube({1.25f, -0.4f, -1.0f}, {0.65f, 1.0f, 0.65f}, -angle, {0.95f, 0.52f, 0.25f});
            drawCube({0.3f, -0.65f, 1.3f}, {0.55f, 0.55f, 0.55f}, angle * 0.5f, {0.72f, 0.40f, 0.78f});

            glBindFramebuffer(GL_FRAMEBUFFER, 0); glDepthMask(GL_FALSE); glDisable(GL_DEPTH_TEST);
            glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
            for (int i = 0; i < 3; ++i) glBindTextureUnit(i, _gBuffer.Texture(static_cast<OpenGL::GBuffer::Channel>(i)));
            glEnable(GL_BLEND); glBlendEquation(GL_FUNC_ADD); glBlendFunc(GL_ONE, GL_ONE);
            if (_directional) {
                _directionalProgram.Bind(); setCommon(_directionalProgram);
                _screenVao.Bind(); OpenGL::Commands::DrawVertices(PrimitiveType::Triangles, 3);
            }
            if (_points) {
                _pointProgram.Bind(); setCommon(_pointProgram); _sphereVao.Bind();
                glEnable(GL_CULL_FACE); glCullFace(GL_BACK); glFrontFace(GL_CCW);
                const std::array<glm::vec3, 3> positions = {{{-2.0f, 1.1f, 1.0f}, {2.1f, 1.0f, 0.4f}, {0.0f, 1.6f, -2.0f}}};
                const std::array<glm::vec3, 3> colors = {{{1.0f, 0.14f, 0.08f}, {0.08f, 0.35f, 1.0f}, {0.15f, 1.0f, 0.25f}}};
                for (size_t i = 0; i < positions.size(); ++i) {
                    glm::vec3 p = positions[i];
                    p.x += 0.4f * std::sin(_time + float(i) * 2.0f);
                    // Solve 1 + linear*r + quadratic*r*r = max(color)*intensity/threshold.
                    constexpr float intensity = 1.5f, threshold = 0.06f, linear = 0.35f, quadratic = 0.44f;
                    const float maxColor = std::max(colors[i].x, std::max(colors[i].y, colors[i].z));
                    const float radius = (-linear + std::sqrt(linear * linear - 4.0f * quadratic * (1.0f - maxColor * intensity / threshold))) / (2.0f * quadratic);
                    auto model = glm::scale(glm::translate(glm::mat4(1), p), glm::vec3(radius));
                    _pointProgram.SetUniform("transform", viewProjection * model);
                    _pointProgram.SetUniform("lightPosition", p); _pointProgram.SetUniform("lightColor", colors[i]);
                    _pointProgram.SetUniform("intensity", intensity);
                    OpenGL::Commands::DrawIndexed(PrimitiveType::Triangles, _sphereIndexCount, DataType::UInt);
                }
            }
            glDisable(GL_CULL_FACE); glDisable(GL_BLEND); glDepthMask(GL_TRUE); glEnable(GL_DEPTH_TEST);
        }
        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev 36: deferred lighting");
            ImGui::Checkbox("Directional light", &_directional);
            ImGui::Checkbox("Point lights", &_points);
            ImGui::Checkbox("Animate", &_animate);
            ImGui::TextUnformatted("WASD/Q,E: move; RMB: look");
            ImGui::TextUnformatted("Light volumes demonstrate tutorial 36 limitations.");
            ImGui::End();
        }
        void onCleanup() override
        {
            _gBuffer.Destroy(); _meshVao.Destroy(); _screenVao.Destroy(); _sphereVao.Destroy();
            _vertexBuffer.Destroy(); _indexBuffer.Destroy(); _sphereVertices.Destroy(); _sphereIndices.Destroy();
            _checkerTexture.Destroy(); _geometryProgram.Destroy(); _directionalProgram.Destroy(); _pointProgram.Destroy();
        }
    private:
        void setCommon(Render::OpenGL::ShaderProgram& program)
        {
            program.SetUniform("positions", 0); program.SetUniform("albedo", 1); program.SetUniform("normals", 2);
            program.SetUniform("screenSize", glm::vec2(float(width()), float(height())));
            program.SetUniform("eyePosition", _camera.getCameraPosition());
        }
        void createSphere()
        {
            using namespace Render;
            constexpr int rings = 24, segments = 32;
            constexpr float pi = 3.14159265358979323846f;
            std::vector<glm::vec3> vertices;
            std::vector<uint32_t> indices;
            for (int y = 0; y <= rings; ++y) {
                const float theta = pi * float(y) / float(rings);
                for (int x = 0; x <= segments; ++x) {
                    const float phi = 2.0f * pi * float(x) / float(segments);
                    vertices.emplace_back(std::sin(theta) * std::cos(phi), std::cos(theta), std::sin(theta) * std::sin(phi));
                }
            }
            for (int y = 0; y < rings; ++y) for (int x = 0; x < segments; ++x) {
                const uint32_t a = uint32_t(y * (segments + 1) + x), b = a + segments + 1;
                indices.insert(indices.end(), {a, a + 1, b, a + 1, b + 1, b});
            }
            _sphereIndexCount = static_cast<uint32_t>(indices.size());
            _sphereVertices.Create(); _sphereVertices.Storage(Core::MakeData(vertices));
            _sphereIndices.Create(); _sphereIndices.Storage(Core::MakeData(indices));
            _sphereVao.Create(); _sphereVao.AttachVertices(0, _sphereVertices, sizeof(glm::vec3));
            _sphereVao.AttachIndices(_sphereIndices); _sphereVao.Attribute({0, 3, DataType::Float, false, 0});
        }
        void drawCube(const glm::vec3& position, const glm::vec3& scale, float angle, const glm::vec3& tint)
        {
            auto world = glm::translate(glm::mat4(1.0f), position);
            world = glm::rotate(world, angle, glm::vec3(0, 1, 0));
            world = glm::scale(world, scale);
            _geometryProgram.SetUniform("world", world);
            _geometryProgram.SetUniform("tint", tint);
            Render::OpenGL::Commands::DrawIndexed(Render::PrimitiveType::Triangles, _indexCount, Render::DataType::UInt);
        }

        void createGeometry()
        {
            using namespace Render;
            using Deferred35::Vertex;
            const std::array<glm::vec3, 6> normals = {{{1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}, {0,0,1}, {0,0,-1}}};
            const std::array<glm::vec3, 6> tangents = {{{0,1,0}, {0,1,0}, {0,0,1}, {0,0,1}, {1,0,0}, {1,0,0}}};
            const std::array<glm::vec2, 4> uvs = {{{0,0}, {1,0}, {1,1}, {0,1}}};
            std::vector<Vertex> vertices;
            std::vector<uint32_t> indices;
            for (size_t face = 0; face < normals.size(); ++face)
            {
                const auto n = normals[face], u = tangents[face], v = glm::cross(n, u);
                const std::array<glm::vec3, 4> corners = {n-u-v, n+u-v, n+u+v, n-u+v};
                const auto first = static_cast<uint32_t>(vertices.size());
                for (size_t i = 0; i < corners.size(); ++i) vertices.push_back({corners[i], n, uvs[i]});
                indices.insert(indices.end(), {first, first+1, first+2, first, first+2, first+3});
            }
            _indexCount = static_cast<uint32_t>(indices.size());
            _vertexBuffer.Create(); _vertexBuffer.Storage(Core::MakeData(vertices));
            _indexBuffer.Create(); _indexBuffer.Storage(Core::MakeData(indices));
            _meshVao.Create(); _meshVao.AttachVertices(0, _vertexBuffer, sizeof(Vertex));
            _meshVao.AttachIndices(_indexBuffer);
            _meshVao.Attribute({0, 3, DataType::Float, false, offsetof(Vertex, position)});
            _meshVao.Attribute({1, 3, DataType::Float, false, offsetof(Vertex, normal)});
            _meshVao.Attribute({2, 2, DataType::Float, false, offsetof(Vertex, uv)});
        }

        void createCheckerTexture()
        {
            constexpr int size = 64;
            auto image = Assets::MakeEmptyImage(size, size, 4);
            for (int y = 0; y < size; ++y)
                for (int x = 0; x < size; ++x)
                {
                    const uint8_t c = ((x / 8 + y / 8) % 2) ? 215 : 105;
                    auto* pixel = image.pixels.get() + (y * size + x) * 4;
                    pixel[0] = pixel[1] = pixel[2] = c;
                    pixel[3] = 255;
                }
            _checkerTexture.Create();
            _checkerTexture.Upload(image, {.colorSpace = Render::TextureColorSpace::Linear, .mipLevels = 1, .generateMipmaps = false});
            glTextureParameteri(_checkerTexture.NativeHandle(), GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTextureParameteri(_checkerTexture.NativeHandle(), GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        }

        Camera _camera{glm::vec3(0, 3.5f, 9.0f), glm::vec3(0, 1, 0), -90.0f, -20.0f, 4.0f, 0.12f};
        Render::OpenGL::GBuffer _gBuffer;
        Render::OpenGL::Buffer _vertexBuffer, _indexBuffer, _sphereVertices, _sphereIndices;
        Render::OpenGL::VertexArray _meshVao, _screenVao, _sphereVao;
        Render::OpenGL::Texture2D _checkerTexture;
        Render::OpenGL::ShaderProgram _geometryProgram, _directionalProgram, _pointProgram;
        uint32_t _indexCount{}, _sphereIndexCount{};
        float _time{0.35f};
        bool _animate{true}, _directional{true}, _points{true}, _resizePending{};
    };
}

