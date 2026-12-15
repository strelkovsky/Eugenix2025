#pragma once
#include "Engine/Math/Cubemap.h"
#include "SandboxCommon/Scenes/Shadows.h"
#include "SceneDrawing.h"
#include "SandboxCommon/UI/LearnOpenGL/Lighting.h"
#include "GeometryUpload.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

#include <glm/gtc/matrix_transform.hpp>

#include "App/SandboxApp.h"
#include "Render/OpenGL/Buffer.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/VertexArray.h"
#include "39-SilhouetteApp.h"
#include "43-PointShadowApp.h"
#include "TestUtils.h"

namespace Eugenix::LearnPointShadows
{
    inline constexpr std::string_view depthVertex = R"glsl(
#version 460 core
layout(location = 0) in vec3 position;
uniform mat4 model;

void main()
{
    // The geometry shader transforms this world-space position per cubemap face.
    gl_Position = model * vec4(position, 1.0);
}
)glsl";

    inline constexpr std::string_view depthGeometry = R"glsl(
#version 460 core
layout(triangles) in;
layout(triangle_strip, max_vertices = 18) out;
uniform mat4 shadowMatrices[6];
out vec3 fragmentWorldPosition;

void main()
{
    for (int face = 0; face < 6; ++face)
    {
        for (int vertex = 0; vertex < 3; ++vertex)
        {
            gl_Layer = face;
            fragmentWorldPosition = gl_in[vertex].gl_Position.xyz;
            gl_Position = shadowMatrices[face] * gl_in[vertex].gl_Position;
            EmitVertex();
        }
        EndPrimitive();
    }
}
)glsl";

    inline constexpr std::string_view depthFragment = R"glsl(
#version 460 core
in vec3 fragmentWorldPosition;
uniform vec3 lightPosition;
uniform float farPlane;

void main()
{
    gl_FragDepth = length(fragmentWorldPosition - lightPosition) / farPlane;
}
)glsl";

    inline constexpr std::string_view sceneFragment = R"glsl(
#version 460 core
in vec3 worldPosition;
in vec3 worldNormal;
uniform samplerCube depthCube;
uniform vec3 lightPosition;
uniform vec3 tint;
uniform float farPlane;
uniform float bias;
uniform float pcfRadius;
uniform float screenWidth;
uniform int shadowsEnabled;
uniform int usePCF;
uniform int viewMode;
uniform int marker;
out vec4 color;

const vec3 offsets[20] = vec3[20](
    vec3(1,1,1), vec3(1,-1,1), vec3(-1,-1,1), vec3(-1,1,1),
    vec3(1,1,-1), vec3(1,-1,-1), vec3(-1,-1,-1), vec3(-1,1,-1),
    vec3(1,1,0), vec3(1,-1,0), vec3(-1,-1,0), vec3(-1,1,0),
    vec3(1,0,1), vec3(-1,0,1), vec3(1,0,-1), vec3(-1,0,-1),
    vec3(0,1,1), vec3(0,-1,1), vec3(0,-1,-1), vec3(0,1,-1)
);

void main()
{
    if (marker != 0)
    {
        color = vec4(1.0, 0.8, 0.3, 1.0);
        return;
    }

    vec3 fromLight = worldPosition - lightPosition;
    float distance = length(fromLight);
    vec3 toLight = -fromLight / max(distance, 0.0001);
    vec3 n = normalize(worldNormal);
    float diffuse = max(dot(n, toLight), 0.0);
    float hardVisibility = 1.0;
    float softVisibility = 1.0;
    if (shadowsEnabled != 0 && distance > 0.0001 && distance < farPlane)
    {
        float storedDistance = texture(depthCube, fromLight).r * farPlane;
        hardVisibility = distance - bias <= storedDistance ? 1.0 : 0.0;
        softVisibility = 0.0;
        for (int i = 0; i < 20; ++i)
        {
            vec3 sampleDirection = fromLight + offsets[i] * pcfRadius;
            // Avoid an undefined zero cubemap direction near the light.
            if (dot(sampleDirection, sampleDirection) < 0.00000001)
            {
                softVisibility += hardVisibility;
                continue;
            }
            float closest = texture(depthCube, sampleDirection).r * farPlane;
            softVisibility += distance - bias <= closest ? 1.0 : 0.0;
        }
        softVisibility /= 20.0;
    }
    bool soft = usePCF != 0;
    if (viewMode == 2)
    {
        soft = gl_FragCoord.x >= screenWidth * 0.5;
    }
    float visibility = soft ? softVisibility : hardVisibility;
    float attenuation = 1.0 / (1.0 + 0.10 * distance + 0.055 * distance * distance);
    vec3 result = tint * (0.12 + visibility * diffuse * attenuation * 2.2);
    if (viewMode == 1) result = vec3(visibility);
    if (viewMode == 2 && abs(gl_FragCoord.x - screenWidth * 0.5) < 1.0) result = vec3(1.0);
    color = vec4(result, 1.0);
}
)glsl";

    inline constexpr std::string_view previewFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform samplerCube depthCube;
uniform int face;
out vec4 color;

void main()
{
    vec2 p = uv * 2.0 - 1.0;
    vec3 direction;
    if (face == 0) direction = vec3(1, -p.y, -p.x);
    else if (face == 1) direction = vec3(-1, -p.y, p.x);
    else if (face == 2) direction = vec3(p.x, 1, p.y);
    else if (face == 3) direction = vec3(p.x, -1, -p.y);
    else if (face == 4) direction = vec3(p.x, -p.y, 1);
    else direction = vec3(-p.x, -p.y, -1);
    float normalizedDistance = texture(depthCube, direction).r;
    color = vec4(vec3(normalizedDistance), 1.0);
}
)glsl";

    class DepthCube final
    {
    public:
        DepthCube() = default;
        DepthCube(const DepthCube&) = delete;
        DepthCube& operator=(const DepthCube&) = delete;

        void Create(int size)
        {
            glCreateFramebuffers(1, &_framebuffer);
            glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &_texture);
            glTextureStorage2D(_texture, 1, GL_DEPTH_COMPONENT24, size, size);
            glTextureParameteri(_texture, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTextureParameteri(_texture, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTextureParameteri(_texture, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTextureParameteri(_texture, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTextureParameteri(_texture, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
            glTextureParameteri(_texture, GL_TEXTURE_COMPARE_MODE, GL_NONE);
            // Attach the entire cubemap as a layered depth attachment.
            glNamedFramebufferTexture(_framebuffer, GL_DEPTH_ATTACHMENT, _texture, 0);
            glNamedFramebufferDrawBuffer(_framebuffer, GL_NONE);
            glNamedFramebufferReadBuffer(_framebuffer, GL_NONE);
            if (glCheckNamedFramebufferStatus(_framebuffer, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            {
                Destroy();
                throw std::runtime_error("Failed to create layered point shadow cubemap");
            }
        }

        void Bind() const
        {
            glBindFramebuffer(GL_FRAMEBUFFER, _framebuffer);
        }

        GLuint Texture() const
        {
            return _texture;
        }

        void Destroy()
        {
            glDeleteFramebuffers(1, &_framebuffer);
            glDeleteTextures(1, &_texture);
            _framebuffer = 0;
            _texture = 0;
        }

    private:
        GLuint _framebuffer{};
        GLuint _texture{};
    };
}

namespace Eugenix
{
    class LearnOpenGLPointShadowsApp final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            SilhouetteTutorial::BuildProgram(
                _depthProgram,
                LearnPointShadows::depthVertex,
                LearnPointShadows::depthFragment,
                LearnPointShadows::depthGeometry
            );
            _sceneProgram = MakeShaderProgram(PointShadow43::sceneVertex, LearnPointShadows::sceneFragment);
            _previewProgram = MakeShaderProgram(PointShadow43::previewVertex, LearnPointShadows::previewFragment);
            if (!Tutorial::UploadGeometry(Geometry::CreateBox(2, 2, 2), Geometry::VertexFormat::PositionNormal,
                                          _meshArray, _vertices, _indices, _indexCount))
                return false;
            _screenArray.Create();
            _depthCube.Create(shadowSize);
            _wasSeamless = glIsEnabled(GL_TEXTURE_CUBE_MAP_SEAMLESS) == GL_TRUE;
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_settings.animateLight)
            {
                _time += deltaTime;
            }
        }

        void onRender() override
        {
            const auto& objects = Sandbox::Scenes::PointShadowRoom();

            using namespace Render;
            if (width() <= 0 || height() <= 0)
            {
                return;
            }
            const glm::vec3 lightPosition = _settings.lightPosition + glm::vec3(
                _settings.animateLight ? 1.2f * std::cos(_time * 0.6f) : 0.0f,
                0.0f,
                _settings.animateLight ? 1.2f * std::sin(_time * 0.6f) : 0.0f
            );
            const auto shadowMatrices = Math::Cubemap::ViewProjectionsNO(lightPosition, nearPlane, farPlane);

            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glDepthMask(GL_TRUE);
            glDisable(GL_CULL_FACE);
            glDisable(GL_BLEND);
            glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
            _depthCube.Bind();
            OpenGL::Commands::Viewport(0, 0, shadowSize, shadowSize);
            glClear(GL_DEPTH_BUFFER_BIT);
            _depthProgram.Bind(&_stateCache);
            _depthProgram.SetUniform("lightPosition", lightPosition);
            _depthProgram.SetUniform("farPlane", farPlane);
            for (size_t face = 0; face < shadowMatrices.size(); ++face)
                _depthProgram.SetUniform("shadowMatrices[" + std::to_string(face) + "]", shadowMatrices[face]);

            _meshArray.Bind(&_stateCache);
            Tutorial::DrawTintedScene(_depthProgram, objects, _indexCount);

            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            OpenGL::Commands::Viewport(0, 0, width(), height());
            glClearColor(0.035f, 0.050f, 0.075f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            glBindSampler(0, 0);
            glBindTextureUnit(0, _depthCube.Texture());
            if (_settings.viewMode >= 3)
            {
                glDisable(GL_DEPTH_TEST);
                _previewProgram.Bind(&_stateCache);
                _previewProgram.SetUniform("depthCube", 0);
                _previewProgram.SetUniform("face", _settings.viewMode - 3);
                _screenArray.Bind(&_stateCache);
                OpenGL::Commands::DrawVertices(PrimitiveType::Triangles, 3);
                glEnable(GL_DEPTH_TEST);
                return;
            }

            const auto viewProjection = glm::perspective(
                glm::radians(45.0f),
                float(width()) / float(height()),
                0.1f,
                100.0f
            ) * _camera.CalculateViewMatrix();
            _sceneProgram.Bind(&_stateCache);
            _sceneProgram.SetUniform("viewProjection", viewProjection);
            _sceneProgram.SetUniform("lightPosition", lightPosition);
            _sceneProgram.SetUniform("depthCube", 0);
            _sceneProgram.SetUniform("farPlane", farPlane);
            _sceneProgram.SetUniform("bias", _settings.bias);
            _sceneProgram.SetUniform("pcfRadius", _settings.pcfRadius);
            _sceneProgram.SetUniform("screenWidth", float(width()));
            _sceneProgram.SetUniform("shadowsEnabled", _settings.shadows);
            _sceneProgram.SetUniform("usePCF", _settings.pcf);
            _sceneProgram.SetUniform("viewMode", _settings.viewMode);
            _sceneProgram.SetUniform("marker", false);
            _meshArray.Bind(&_stateCache);
            Tutorial::DrawTintedScene(_sceneProgram, objects, _indexCount);

            const auto marker = Sandbox::Scenes::PointShadowMarker(lightPosition);
            _sceneProgram.SetUniform("marker", true);
            Tutorial::DrawTintedScene(_sceneProgram, marker, _indexCount);
        }

        void onDebugUI() override
        {
            Sandbox::UI::DrawPointShadows(_settings, shadowSize);
        }

        void onCleanup() override
        {
            if (!_wasSeamless)
            {
                glDisable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
            }
            _depthCube.Destroy();
            _meshArray.Destroy();
            _screenArray.Destroy();
            _vertices.Destroy();
            _indices.Destroy();
            _depthProgram.Destroy();
            _sceneProgram.Destroy();
            _previewProgram.Destroy();
        }

    private:
        static constexpr int shadowSize = 512;
        static constexpr float nearPlane = 0.1f;
        static constexpr float farPlane = 18.0f;
        Camera _camera
        {
            glm::vec3(7.0f, 5.5f, 11.0f),
            glm::vec3(0.0f, 1.0f, 0.0f),
            -122.0f,
            -20.0f,
            4.0f,
            0.12f
        };
        Render::OpenGL::Buffer _vertices;
        Render::OpenGL::Buffer _indices;
        Render::OpenGL::VertexArray _meshArray;
        Render::OpenGL::VertexArray _screenArray;
        Render::OpenGL::ShaderProgram _depthProgram;
        Render::OpenGL::ShaderProgram _sceneProgram;
        Render::OpenGL::ShaderProgram _previewProgram;
        LearnPointShadows::DepthCube _depthCube;
        Sandbox::UI::PointShadowsSettings _settings;
        uint32_t _indexCount{};
        float _time{};
        bool _wasSeamless{};
    };
}
