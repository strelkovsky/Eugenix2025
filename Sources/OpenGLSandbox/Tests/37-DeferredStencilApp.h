#pragma once

#include "36-DeferredLightingApp.h"

namespace Eugenix::Deferred37
{
    inline constexpr std::string_view stencilFragment = R"glsl(
#version 460 core
void main() { }
)glsl";
    inline constexpr std::string_view presentFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D lighting;
out vec4 color;
void main() { color = vec4(texture(lighting, uv).rgb, 1.0); }
)glsl";

    // Separate FBOs avoid sampling textures that are attached to the active draw FBO.
    // Both FBOs share the same depth/stencil renderbuffer.
    class Buffers final
    {
    public:
        enum Channel : size_t { Position, Albedo, Normal, UV, Count };
        Buffers() = default;
        Buffers(const Buffers&) = delete;
        Buffers& operator=(const Buffers&) = delete;
        void Resize(int width, int height)
        {
            if (width <= 0 || height <= 0 || (_geometry && _width == width && _height == height)) return;
            Buffers next;
            try { next.create(width, height); } catch (...) { next.Destroy(); throw; }
            std::swap(_geometry, next._geometry); std::swap(_lightingFbo, next._lightingFbo);
            std::swap(_depthStencil, next._depthStencil); std::swap(_lighting, next._lighting);
            std::swap(_textures, next._textures); std::swap(_width, next._width); std::swap(_height, next._height);
            next.Destroy();
        }
        void BindForGeometry() const { glBindFramebuffer(GL_FRAMEBUFFER, _geometry); }
        void BindForLighting() const { glBindFramebuffer(GL_FRAMEBUFFER, _lightingFbo); }
        GLuint Texture(Channel channel) const { return _textures[channel]; }
        GLuint LightingTexture() const { return _lighting; }
        void Destroy()
        {
            if (_geometry) glDeleteFramebuffers(1, &_geometry);
            if (_lightingFbo) glDeleteFramebuffers(1, &_lightingFbo);
            if (_depthStencil) glDeleteRenderbuffers(1, &_depthStencil);
            if (_lighting) glDeleteTextures(1, &_lighting);
            glDeleteTextures(static_cast<GLsizei>(_textures.size()), _textures.data());
            _geometry = _lightingFbo = _depthStencil = _lighting = 0;
            _textures.fill(0); _width = _height = 0;
        }
    private:
        void create(int width, int height)
        {
            GLint attachments = 0, draws = 0;
            glGetIntegerv(GL_MAX_COLOR_ATTACHMENTS, &attachments); glGetIntegerv(GL_MAX_DRAW_BUFFERS, &draws);
            if (attachments < Count || draws < Count) throw std::runtime_error("Deferred 37 requires four color attachments");
            _width = width; _height = height;
            glCreateFramebuffers(1, &_geometry); glCreateFramebuffers(1, &_lightingFbo);
            glCreateTextures(GL_TEXTURE_2D, static_cast<GLsizei>(Count), _textures.data());
            constexpr std::array<GLenum, Count> formats = {GL_RGBA16F, GL_RGBA8, GL_RGBA16F, GL_RG16F};
            constexpr std::array<GLenum, Count> targets = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2, GL_COLOR_ATTACHMENT3};
            for (size_t i = 0; i < Count; ++i) {
                glTextureStorage2D(_textures[i], 1, formats[i], width, height);
                glTextureParameteri(_textures[i], GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                glTextureParameteri(_textures[i], GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                glTextureParameteri(_textures[i], GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTextureParameteri(_textures[i], GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                glNamedFramebufferTexture(_geometry, targets[i], _textures[i], 0);
            }
            glNamedFramebufferDrawBuffers(_geometry, static_cast<GLsizei>(Count), targets.data());
            glCreateTextures(GL_TEXTURE_2D, 1, &_lighting);
            glTextureStorage2D(_lighting, 1, GL_RGBA16F, width, height);
            glTextureParameteri(_lighting, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTextureParameteri(_lighting, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTextureParameteri(_lighting, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTextureParameteri(_lighting, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glNamedFramebufferTexture(_lightingFbo, GL_COLOR_ATTACHMENT0, _lighting, 0);
            glNamedFramebufferDrawBuffer(_lightingFbo, GL_COLOR_ATTACHMENT0);
            glCreateRenderbuffers(1, &_depthStencil);
            glNamedRenderbufferStorage(_depthStencil, GL_DEPTH24_STENCIL8, width, height);
            glNamedFramebufferRenderbuffer(_geometry, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, _depthStencil);
            glNamedFramebufferRenderbuffer(_lightingFbo, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, _depthStencil);
            if (glCheckNamedFramebufferStatus(_geometry, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE ||
                glCheckNamedFramebufferStatus(_lightingFbo, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
                throw std::runtime_error("Failed to create deferred 37 framebuffers");
        }
        GLuint _geometry{}, _lightingFbo{}, _depthStencil{}, _lighting{};
        std::array<GLuint, Count> _textures{};
        int _width{}, _height{};
    };
}

namespace Eugenix
{
    class OGLDevDeferred37App final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _geometryProgram = MakeShaderProgram(Deferred35::geometryVertex, Deferred35::geometryFragment);
            _directionalProgram = MakeShaderProgram(Deferred35::displayVertex, Deferred36::directionalFragment);
            _pointProgram = MakeShaderProgram(Deferred36::lightVertex, Deferred36::pointFragment);
            _stencilProgram = MakeShaderProgram(Deferred36::lightVertex, Deferred37::stencilFragment);
            _presentProgram = MakeShaderProgram(Deferred35::displayVertex, Deferred37::presentFragment);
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
            glDisable(GL_BLEND); glDisable(GL_CULL_FACE); glDisable(GL_STENCIL_TEST); glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE);
            glClearColor(0, 0, 0, 0); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            _geometryProgram.Bind(); _geometryProgram.SetUniform("viewProjection", viewProjection);
            _geometryProgram.SetUniform("albedoTexture", 0); _checkerTexture.Bind(0); _meshVao.Bind();
            const float angle = _time * 0.35f;
            drawCube({0, -1.35f, 0}, {4.0f, 0.12f, 3.2f}, 0, {0.52f, 0.65f, 0.47f});
            drawCube({-1.3f, -0.2f, 0}, {0.85f, 0.85f, 0.85f}, angle, {0.35f, 0.65f, 0.90f});
            drawCube({1.25f, -0.4f, -1.0f}, {0.65f, 1.0f, 0.65f}, -angle, {0.95f, 0.52f, 0.25f});
            drawCube({0.3f, -0.65f, 1.3f}, {0.55f, 0.55f, 0.55f}, angle * 0.5f, {0.72f, 0.40f, 0.78f});

            // The lighting framebuffer shares geometry depth/stencil but has its own color texture.
            _gBuffer.BindForLighting(); glDepthMask(GL_FALSE); glDisable(GL_DEPTH_TEST);
            glClearColor(0, 0, 0, 0); glClear(GL_COLOR_BUFFER_BIT);
            for (int i = 0; i < 3; ++i) glBindTextureUnit(i, _gBuffer.Texture(static_cast<Deferred37::Buffers::Channel>(i)));
            glEnable(GL_BLEND); glBlendEquation(GL_FUNC_ADD); glBlendFunc(GL_ONE, GL_ONE);
            if (_directional) {
                _directionalProgram.Bind(); setCommon(_directionalProgram);
                _screenVao.Bind(); OpenGL::Commands::DrawVertices(PrimitiveType::Triangles, 3);
            }
            if (_points) {
                _sphereVao.Bind(); glFrontFace(GL_CCW);
                const std::array<glm::vec3, 3> positions = {{{-2.0f, 1.1f, 1.0f}, {2.1f, 1.0f, 0.4f}, {0.0f, 1.6f, -2.0f}}};
                const std::array<glm::vec3, 3> colors = {{{1.0f, 0.14f, 0.08f}, {0.08f, 0.35f, 1.0f}, {0.15f, 1.0f, 0.25f}}};
                // Depth clamp keeps the closed volumes valid at the near and far planes,
                // including when the camera is inside a light volume.
                glEnable(GL_DEPTH_CLAMP); glEnable(GL_STENCIL_TEST);
                for (size_t i = 0; i < positions.size(); ++i) {
                    glm::vec3 p = positions[i];
                    p.x += 0.4f * std::sin(_time + float(i) * 2.0f);
                    constexpr float intensity = 1.5f, threshold = 0.06f, linear = 0.35f, quadratic = 0.44f;
                    const float maxColor = std::max(colors[i].x, std::max(colors[i].y, colors[i].z));
                    const float radius = (-linear + std::sqrt(linear * linear - 4.0f * quadratic * (1.0f - maxColor * intensity / threshold))) / (2.0f * quadratic);
                    const auto model = glm::scale(glm::translate(glm::mat4(1), p), glm::vec3(radius));
                    const auto transform = viewProjection * model;

                    // Z-fail stencil: back faces behind scene increment, front faces decrement.
                    glDisable(GL_BLEND); glDisable(GL_CULL_FACE); glEnable(GL_DEPTH_TEST);
                    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE); glStencilMask(0xff);
                    glClearStencil(0); glClear(GL_STENCIL_BUFFER_BIT);
                    glStencilFunc(GL_ALWAYS, 0, 0xff);
                    glStencilOpSeparate(GL_BACK, GL_KEEP, GL_INCR_WRAP, GL_KEEP);
                    glStencilOpSeparate(GL_FRONT, GL_KEEP, GL_DECR_WRAP, GL_KEEP);
                    _stencilProgram.Bind(); _stencilProgram.SetUniform("transform", transform);
                    OpenGL::Commands::DrawIndexed(PrimitiveType::Triangles, _sphereIndexCount, DataType::UInt);

                    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE); glStencilMask(0);
                    glStencilFunc(GL_NOTEQUAL, 0, 0xff); glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
                    glDisable(GL_DEPTH_TEST); glEnable(GL_CULL_FACE); glCullFace(GL_FRONT);
                    glEnable(GL_BLEND); glBlendEquation(GL_FUNC_ADD); glBlendFunc(GL_ONE, GL_ONE);
                    _pointProgram.Bind(); setCommon(_pointProgram);
                    _pointProgram.SetUniform("transform", transform);
                    _pointProgram.SetUniform("lightPosition", p); _pointProgram.SetUniform("lightColor", colors[i]);
                    _pointProgram.SetUniform("intensity", intensity);
                    OpenGL::Commands::DrawIndexed(PrimitiveType::Triangles, _sphereIndexCount, DataType::UInt);
                }
                glDisable(GL_DEPTH_CLAMP); glDisable(GL_STENCIL_TEST);
            }
            // Resolve linear HDR accumulation into the window; framebuffer sRGB handles output encoding.
            glDisable(GL_BLEND); glDisable(GL_CULL_FACE); glStencilMask(0xff);
            glBindFramebuffer(GL_FRAMEBUFFER, 0); glDisable(GL_DEPTH_TEST);
            _presentProgram.Bind(); _presentProgram.SetUniform("lighting", 0);
            glBindTextureUnit(0, _gBuffer.LightingTexture()); _screenVao.Bind();
            OpenGL::Commands::DrawVertices(PrimitiveType::Triangles, 3);
            glDepthMask(GL_TRUE); glEnable(GL_DEPTH_TEST);
        }
        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev 37: stencil light volumes");
            ImGui::Checkbox("Directional light", &_directional);
            ImGui::Checkbox("Point lights", &_points);
            ImGui::Checkbox("Animate", &_animate);
            if (ImGui::Button("Camera inside red light"))
                _camera = Camera(glm::vec3(-2.0f, 1.1f, 1.0f), glm::vec3(0, 1, 0), -90.0f, -10.0f, 4.0f, 0.12f);
            ImGui::SameLine();
            if (ImGui::Button("Reset camera"))
                _camera = Camera(glm::vec3(0, 3.5f, 9.0f), glm::vec3(0, 1, 0), -90.0f, -20.0f, 4.0f, 0.12f);
            ImGui::TextUnformatted("WASD/Q,E: move; RMB: look");
            ImGui::TextUnformatted("Stencil restricts each point light to its volume.");
            ImGui::End();
        }
        void onCleanup() override
        {
            _gBuffer.Destroy(); _meshVao.Destroy(); _screenVao.Destroy(); _sphereVao.Destroy();
            _vertexBuffer.Destroy(); _indexBuffer.Destroy(); _sphereVertices.Destroy(); _sphereIndices.Destroy();
            _checkerTexture.Destroy(); _geometryProgram.Destroy(); _directionalProgram.Destroy(); _pointProgram.Destroy();
            _stencilProgram.Destroy(); _presentProgram.Destroy();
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
        Deferred37::Buffers _gBuffer;
        Render::OpenGL::Buffer _vertexBuffer, _indexBuffer, _sphereVertices, _sphereIndices;
        Render::OpenGL::VertexArray _meshVao, _screenVao, _sphereVao;
        Render::OpenGL::Texture2D _checkerTexture;
        Render::OpenGL::ShaderProgram _geometryProgram, _directionalProgram, _pointProgram, _stencilProgram, _presentProgram;
        uint32_t _indexCount{}, _sphereIndexCount{};
        float _time{0.35f};
        bool _animate{true}, _directional{true}, _points{true}, _resizePending{};
    };
}

