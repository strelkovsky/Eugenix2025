#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <string_view>
#include <vector>

#include <imgui.h>
#include <glm/gtc/matrix_transform.hpp>

#include "App/SandboxApp.h"
#include "Assets/Image.h"
#include "Core/Data.h"
#include "Render/OpenGL/Buffer.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/Texture2D.h"
#include "Render/OpenGL/VertexArray.h"
#include "TestUtils.h"

namespace Eugenix::TessellationTutorial
{
    struct Vertex { glm::vec3 position; glm::vec2 uv; };

    inline constexpr std::string_view vertexShader = R"glsl(
#version 460 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec2 uv;
out vec2 uvVS;
void main() {
    gl_Position = vec4(position, 1.0);
    uvVS = uv;
}
)glsl";

    inline constexpr std::string_view controlShader = R"glsl(
#version 460 core
layout(vertices = 3) out;
in vec2 uvVS[];
out vec2 uvTC[];
uniform vec3 cameraPosition;
uniform float tessLevel;
uniform int adaptive;

// Both patches sharing an edge use its same endpoints, so they choose the
// same level and do not crack when the camera moves.
float edgeLevel(vec3 a, vec3 b) {
    if (adaptive == 0) return tessLevel;
    float d = distance(cameraPosition, (a + b) * 0.5);
    return clamp(tessLevel * 8.0 / max(d, 1.0), 1.0, tessLevel);
}
void main() {
    gl_out[gl_InvocationID].gl_Position = gl_in[gl_InvocationID].gl_Position;
    uvTC[gl_InvocationID] = uvVS[gl_InvocationID];
    if (gl_InvocationID == 0) {
        vec3 a = gl_in[0].gl_Position.xyz;
        vec3 b = gl_in[1].gl_Position.xyz;
        vec3 c = gl_in[2].gl_Position.xyz;
        gl_TessLevelOuter[0] = edgeLevel(b, c);
        gl_TessLevelOuter[1] = edgeLevel(c, a);
        gl_TessLevelOuter[2] = edgeLevel(a, b);
        gl_TessLevelInner[0] = max(gl_TessLevelOuter[0], max(gl_TessLevelOuter[1], gl_TessLevelOuter[2]));
    }
}
)glsl";

    inline constexpr std::string_view evaluationShader = R"glsl(
#version 460 core
layout(triangles, equal_spacing, ccw) in;
in vec2 uvTC[];
out vec3 worldPosition;
out vec3 worldNormal;
out vec2 surfaceUV;
uniform mat4 viewProjection;
uniform sampler2D heightMap;
uniform float displacement;

float heightAt(vec2 uv) { return textureLod(heightMap, clamp(uv, 0.0, 1.0), 0.0).r; }
void main() {
    vec3 bary = gl_TessCoord;
    vec3 p = gl_in[0].gl_Position.xyz * bary.x + gl_in[1].gl_Position.xyz * bary.y + gl_in[2].gl_Position.xyz * bary.z;
    surfaceUV = uvTC[0] * bary.x + uvTC[1] * bary.y + uvTC[2] * bary.z;
    p.y += heightAt(surfaceUV) * displacement;
    vec2 texel = 1.0 / vec2(textureSize(heightMap, 0));
    float dx = (heightAt(surfaceUV + vec2(texel.x, 0)) - heightAt(surfaceUV - vec2(texel.x, 0))) / (2.0 * texel.x);
    float dz = (heightAt(surfaceUV + vec2(0, texel.y)) - heightAt(surfaceUV - vec2(0, texel.y))) / (2.0 * texel.y);
    worldNormal = normalize(vec3(-dx * displacement / 8.0, 1.0, -dz * displacement / 8.0));
    worldPosition = p;
    gl_Position = viewProjection * vec4(p, 1.0);
}
)glsl";

    inline constexpr std::string_view fragmentShader = R"glsl(
#version 460 core
in vec3 worldPosition;
in vec3 worldNormal;
in vec2 surfaceUV;
uniform int wireframePass;
out vec4 color;
void main() {
    if (wireframePass != 0) { color = vec4(0.03, 0.04, 0.05, 1.0); return; }
    vec3 light = normalize(vec3(3.0, 6.0, 4.0) - worldPosition);
    float diffuse = max(dot(normalize(worldNormal), light), 0.0);
    vec3 base = mix(vec3(0.16, 0.28, 0.12), vec3(0.60, 0.48, 0.31), clamp(worldPosition.y * 0.5, 0.0, 1.0));
    color = vec4(base * (0.25 + 0.75 * diffuse), 1.0);
}
)glsl";

    inline void BuildProgram(Render::OpenGL::ShaderProgram& program,
                             std::string_view vertex = vertexShader,
                             std::string_view control = controlShader,
                             std::string_view evaluation = evaluationShader,
                             std::string_view fragment = fragmentShader)
    {
        using namespace Render;
        OpenGL::ShaderStage vs{ShaderStageType::Vertex};
        OpenGL::ShaderStage tcs{ShaderStageType::TessellationControl};
        OpenGL::ShaderStage tes{ShaderStageType::TessellationEvaluation};
        OpenGL::ShaderStage fs{ShaderStageType::Fragment};
        const auto cleanup = [&] {
            for (auto* stage : {&vs, &tcs, &tes, &fs})
                if (stage->NativeHandle()) stage->Destroy();
        };
        try
        {
            vs.Create(); vs.CompileGLSL(vertex);
            tcs.Create(); tcs.CompileGLSL(control);
            tes.Create(); tes.CompileGLSL(evaluation);
            fs.Create(); fs.CompileGLSL(fragment);
            program.Create();
            program.AttachStage(vs).AttachStage(tcs).AttachStage(tes).AttachStage(fs).Build();
            cleanup();
        }
        catch (...)
        {
            cleanup();
            if (program.NativeHandle()) program.Destroy();
            throw;
        }
    }
}

namespace Eugenix
{
    class OGLDevTessellationApp final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            GLint patchVertices = 0, maxLevel = 0;
            glGetIntegerv(GL_MAX_PATCH_VERTICES, &patchVertices);
            glGetIntegerv(GL_MAX_TESS_GEN_LEVEL, &maxLevel);
            if (patchVertices < 3 || maxLevel < 1)
                throw std::runtime_error("This OpenGL context does not support three-point tessellation patches");
            _maxTessLevel = static_cast<float>(std::min(maxLevel, 32));
            _tessLevel = std::min(_tessLevel, _maxTessLevel);
            TessellationTutorial::BuildProgram(_program);
            createTerrain();
            glEnable(GL_DEPTH_TEST);
            glDisable(GL_CULL_FACE);
            glClearColor(0.08f, 0.11f, 0.16f, 1.0f);
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
        }

        void onRender() override
        {
            using namespace Render;
            OpenGL::Commands::Viewport(0, 0, width(), height());
            OpenGL::Commands::Clear(ClearFlags::Color | ClearFlags::Depth);
            const auto viewProjection = glm::perspective(glm::radians(45.0f),
                float(width()) / float(height()), 0.1f, 100.0f) * _camera.CalculateViewMatrix();
            _program.Bind();
            _program.SetUniform("viewProjection", viewProjection);
            _program.SetUniform("cameraPosition", _camera.getCameraPosition());
            _program.SetUniform("tessLevel", _tessLevel);
            _program.SetUniform("adaptive", _adaptive ? 1 : 0);
            _program.SetUniform("displacement", _displacement);
            _program.SetUniform("heightMap", 0);
            _heightMap.Bind(0);
            _vao.Bind();
            OpenGL::Commands::PatchVertices(3);

            glEnable(GL_POLYGON_OFFSET_FILL);
            glPolygonOffset(1.0f, 1.0f);
            _program.SetUniform("wireframePass", 0);
            OpenGL::Commands::DrawIndexed(PrimitiveType::Patches, 6, DataType::UInt);
            glDisable(GL_POLYGON_OFFSET_FILL);
            if (_wireframe)
            {
                glDepthFunc(GL_LEQUAL);
                glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
                _program.SetUniform("wireframePass", 1);
                OpenGL::Commands::DrawIndexed(PrimitiveType::Patches, 6, DataType::UInt);
                glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
                glDepthFunc(GL_LESS);
            }
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(380, 185), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev 30: Basic Tessellation");
            ImGui::SetNextItemWidth(200.0f);
            ImGui::SliderFloat("Tessellation level", &_tessLevel, 1.0f, _maxTessLevel, "%.0f");
            ImGui::SetNextItemWidth(200.0f);
            ImGui::SliderFloat("Displacement", &_displacement, 0.0f, 3.0f);
            ImGui::Checkbox("Adaptive to camera distance", &_adaptive);
            ImGui::Checkbox("Show generated triangles", &_wireframe);
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::TextUnformatted("Z: toggle wireframe; +/-: displacement.");
            ImGui::End();
        }

        void onKeyHandle(int key, int, int action, int) override
        {
            if (action != GLFW_PRESS && action != GLFW_REPEAT) return;
            if (key == GLFW_KEY_Z && action == GLFW_PRESS) _wireframe = !_wireframe;
            if (key == GLFW_KEY_EQUAL || key == GLFW_KEY_KP_ADD) _displacement = std::min(3.0f, _displacement + 0.1f);
            if (key == GLFW_KEY_MINUS || key == GLFW_KEY_KP_SUBTRACT) _displacement = std::max(0.0f, _displacement - 0.1f);
        }

        void onCleanup() override
        {
            _vao.Destroy(); _vertexBuffer.Destroy(); _indexBuffer.Destroy();
            _heightMap.Destroy(); _program.Destroy();
        }

    private:
        void createTerrain()
        {
            using namespace Render;
            using TessellationTutorial::Vertex;
            const std::vector<Vertex> vertices = {
                {{-4,0,-4},{0,0}}, {{-4,0,4},{0,1}}, {{4,0,4},{1,1}}, {{4,0,-4},{1,0}}
            };
            const std::vector<uint32_t> indices = {0,1,2, 0,2,3};
            _vertexBuffer.Create(); _vertexBuffer.Storage(Core::MakeData(vertices));
            _indexBuffer.Create(); _indexBuffer.Storage(Core::MakeData(indices));
            _vao.Create(); _vao.AttachVertices(0, _vertexBuffer, sizeof(Vertex));
            _vao.AttachIndices(_indexBuffer);
            _vao.Attribute({0, 3, DataType::Float, false, offsetof(Vertex, position)});
            _vao.Attribute({1, 2, DataType::Float, false, offsetof(Vertex, uv)});

            // A generated height map keeps the sample independent of external assets.
            constexpr int size = 128;
            auto image = Assets::MakeEmptyImage(size, size, 1);
            for (int y = 0; y < size; ++y)
                for (int x = 0; x < size; ++x)
                {
                    const float u = float(x) / (size - 1), v = float(y) / (size - 1);
                    const auto hill = [](float x, float y, float cx, float cy, float scale) {
                        const float dx = x - cx, dy = y - cy;
                        return std::exp(-(dx * dx + dy * dy) * scale);
                    };
                    const float h = std::clamp(0.65f * hill(u, v, 0.34f, 0.45f, 28.0f) +
                                               0.45f * hill(u, v, 0.72f, 0.68f, 45.0f) +
                                               0.16f * hill(u, v, 0.58f, 0.23f, 75.0f), 0.0f, 1.0f);
                    image.pixels[y * size + x] = static_cast<uint8_t>(h * 255.0f);
                }
            _heightMap.Create();
            _heightMap.Upload(image, {.colorSpace = TextureColorSpace::Linear, .mipLevels = 1, .generateMipmaps = false});
            glTextureParameteri(_heightMap.NativeHandle(), GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTextureParameteri(_heightMap.NativeHandle(), GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTextureParameteri(_heightMap.NativeHandle(), GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTextureParameteri(_heightMap.NativeHandle(), GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }

        Camera _camera{glm::vec3(0, 4.5f, 8), glm::vec3(0, 1, 0), -90.0f, -28.0f, 4.0f, 0.12f};
        Render::OpenGL::Buffer _vertexBuffer, _indexBuffer;
        Render::OpenGL::VertexArray _vao;
        Render::OpenGL::Texture2D _heightMap;
        Render::OpenGL::ShaderProgram _program;
        float _tessLevel{16.0f}, _maxTessLevel{32.0f}, _displacement{1.8f};
        bool _adaptive{true}, _wireframe{true};
    };
}
