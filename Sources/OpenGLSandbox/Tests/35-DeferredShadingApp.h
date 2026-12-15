#pragma once
#include "GeometryUpload.h"
#include "SandboxCommon/Scenes/Deferred.h"
#include "SceneDrawing.h"
#include "SandboxCommon/UI/OGLDev/Lighting.h"
#include "SandboxCommon/Imaging/Patterns.h"
#include "TextureUpload.h"

#include <cmath>
#include <string_view>

#include <glm/gtc/matrix_transform.hpp>

#include "App/SandboxApp.h"
#include "Render/OpenGL/Buffer.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/GBuffer.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/Texture2D.h"
#include "Render/OpenGL/VertexArray.h"
#include "TestUtils.h"

namespace Eugenix::Deferred35
{
    inline constexpr std::string_view geometryVertex = R"glsl(
#version 460 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 uv;
struct Instance { mat4 model; vec4 attributes; };
layout(std430, binding = 2) readonly buffer InstanceData { Instance instances[]; };
uniform bool useInstances;
uniform vec3 tint;
flat out vec3 instanceTint;
uniform mat4 world;
uniform mat4 viewProjection;
out vec3 worldPosition;
out vec3 worldNormal;
out vec2 texCoord;
void main() {
    int index = gl_BaseInstance + gl_InstanceID;
    mat4 transform = useInstances ? instances[index].model : world;
    instanceTint = useInstances ? instances[index].attributes.rgb : tint;
    vec4 p = transform * vec4(position, 1.0);
    worldPosition = p.xyz;
    worldNormal = transpose(inverse(mat3(transform))) * normal;
    texCoord = uv;
    gl_Position = viewProjection * p;
}
)glsl";

    // One geometry pass writes all four attributes using MRT.
    inline constexpr std::string_view geometryFragment = R"glsl(
#version 460 core
in vec3 worldPosition;
in vec3 worldNormal;
in vec2 texCoord;
uniform sampler2D albedoTexture;
flat in vec3 instanceTint;
layout(location = 0) out vec4 outPosition;
layout(location = 1) out vec4 outAlbedo;
layout(location = 2) out vec4 outNormal;
layout(location = 3) out vec2 outUV;
void main() {
    outPosition = vec4(worldPosition, 1.0);
    outAlbedo = vec4(texture(albedoTexture, texCoord).rgb * instanceTint, 1.0);
    outNormal = vec4(normalize(worldNormal), 1.0);
    outUV = texCoord;
}
)glsl";

    inline constexpr std::string_view displayVertex = R"glsl(
#version 460 core
out vec2 uv;
void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    uv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)glsl";

    inline constexpr std::string_view displayFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D positions;
uniform sampler2D albedo;
uniform sampler2D normals;
uniform sampler2D texCoords;
uniform int viewMode;
out vec4 color;

vec3 visualize(int channel, vec2 screenUV) {
    vec4 p = texture(positions, screenUV);
    if (p.a < 0.5) return vec3(0.055, 0.07, 0.10);
    if (channel == 1) return clamp(p.xyz / 10.0 + 0.5, 0.0, 1.0);
    if (channel == 2) return texture(albedo, screenUV).rgb;
    if (channel == 3) return texture(normals, screenUV).xyz * 0.5 + 0.5;
    return vec3(texture(texCoords, screenUV).rg, 0.0);
}
void main() {
    int channel = viewMode;
    vec2 sampleUV = uv;
    if (viewMode == 0) {
        bool right = uv.x >= 0.5;
        bool top = uv.y >= 0.5;
        channel = top ? (right ? 2 : 1) : (right ? 4 : 3);
        sampleUV = fract(uv * 2.0);
    }
    color = vec4(visualize(channel, sampleUV), 1.0);
}
)glsl";
}

namespace Eugenix
{
    class OGLDevDeferred35App final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _geometryProgram = MakeShaderProgram(Deferred35::geometryVertex, Deferred35::geometryFragment);
            _displayProgram = MakeShaderProgram(Deferred35::displayVertex, Deferred35::displayFragment);
            if (!Tutorial::UploadGeometry(Sandbox::Scenes::DeferredCube().data, Geometry::VertexFormat::Textured,
                                          _meshVao, _vertexBuffer, _indexBuffer, _indexCount))
                return false;
            Tutorial::UploadTexture(_checkerTexture, Sandbox::Patterns::DeferredChecker());
            _screenVao.Create();
            _gBuffer.Resize(width(), height());
            glEnable(GL_DEPTH_TEST);
            glDisable(GL_CULL_FACE);
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_settings.rotate) _angle += deltaTime * 0.45f;
        }

        // Defer allocation and error handling until the render loop, outside
        // the GLFW callback.
        void onResize() override { _resizePending = true; }

        void onRender() override
        {
            using namespace Render;
            if (_resizePending)
            {
                _gBuffer.Resize(width(), height());
                _resizePending = false;
            }
            const auto viewProjection = glm::perspective(glm::radians(45.0f),
                float(width()) / float(height()), 0.1f, 100.0f) * _camera.CalculateViewMatrix();

            _gBuffer.BindForGeometry();
            OpenGL::Commands::Viewport(0, 0, width(), height());
            glEnable(GL_DEPTH_TEST);
            glDepthMask(GL_TRUE);
            glClearColor(0, 0, 0, 0);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            _geometryProgram.Bind(&_stateCache);
            _geometryProgram.SetUniform("viewProjection", viewProjection);
            _geometryProgram.SetUniform("albedoTexture", 0);
            _checkerTexture.Bind(0);
            _meshVao.Bind(&_stateCache);

            Sandbox::Scenes::QueueDeferredScene(_geometryQueue, _camera.getCameraPosition(),
                                                _angle, -_angle * 0.7f,
                                                {viewProjection, Math::Frustum::NearNO,
                                                 _queueStats.frustumCulling, &_queueDebug});
            Tutorial::DrawQueue(_geometryProgram, _geometryQueue, _indexCount, _queueStats,
                                _sceneInstances, Sandbox::Scenes::InstanceLayout::Deferred);

            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glDisable(GL_DEPTH_TEST);
            glClearColor(0.055f, 0.07f, 0.10f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            _displayProgram.Bind(&_stateCache);
            _displayProgram.SetUniform("positions", 0);
            _displayProgram.SetUniform("albedo", 1);
            _displayProgram.SetUniform("normals", 2);
            _displayProgram.SetUniform("texCoords", 3);
            _queueDebug.fourViews = _settings.viewMode == 0;
            _displayProgram.SetUniform("viewMode", _settings.viewMode);
            for (int i = 0; i < static_cast<int>(OpenGL::GBuffer::Count); ++i)
                glBindTextureUnit(i, _gBuffer.Texture(static_cast<OpenGL::GBuffer::Channel>(i)));
            _screenVao.Bind(&_stateCache);
            OpenGL::Commands::DrawVertices(PrimitiveType::Triangles, 3);
            glEnable(GL_DEPTH_TEST);
        }

        void onDebugUI() override
        {
            Sandbox::UI::DrawDeferredShading(_settings);
        }

        void onKeyHandle(int key, int, int action, int) override
        {
            if (action == GLFW_PRESS && key >= GLFW_KEY_1 && key <= GLFW_KEY_5)
                _settings.viewMode = key - GLFW_KEY_1;
        }

        void onCleanup() override
        {
            _sceneInstances.Destroy();
            _gBuffer.Destroy(); _meshVao.Destroy(); _screenVao.Destroy();
            _vertexBuffer.Destroy(); _indexBuffer.Destroy(); _checkerTexture.Destroy();
            _geometryProgram.Destroy(); _displayProgram.Destroy();
        }

    private:
        Camera _camera{glm::vec3(0, 3.5f, 9.0f), glm::vec3(0, 1, 0), -90.0f, -20.0f, 4.0f, 0.12f};
        Render::OpenGL::GBuffer _gBuffer;
        Render::OpenGL::Buffer _vertexBuffer, _indexBuffer;
        Render::OpenGL::VertexArray _meshVao, _screenVao;
        Render::OpenGL::Texture2D _checkerTexture;
        Render::OpenGL::ShaderProgram _geometryProgram, _displayProgram;
        Render::RenderQueue _geometryQueue;
        Render::OpenGL::Buffer _sceneInstances;
        uint32_t _indexCount{};
        float _angle{0.35f};
        Sandbox::UI::DeferredShadingSettings _settings;
        bool _resizePending{};
    };
}
