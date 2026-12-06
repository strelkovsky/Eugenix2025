#pragma once

#include <array>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string_view>

#include <imgui.h>
#include <glm/gtc/matrix_transform.hpp>

#include "App/SandboxApp.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/VertexArray.h"
#include "TestUtils.h"

namespace Eugenix::LearnAreaLights
{
    inline constexpr std::string_view vertex = R"glsl(
#version 460 core
uniform mat4 viewProjection;
uniform vec3 lightCenter;
uniform vec2 lightSize;
uniform int drawLight;
out vec3 worldPosition;
void main()
{
    const vec2 p[6] = vec2[6](vec2(-1,-1), vec2(1,-1), vec2(1,1), vec2(-1,-1), vec2(1,1), vec2(-1,1));
    vec2 xz = p[gl_VertexID] * (drawLight != 0 ? lightSize * 0.5 : vec2(6.0));
    worldPosition = drawLight != 0 ? lightCenter + vec3(xz.x, 0, xz.y) : vec3(xz.x, 0, xz.y);
    gl_Position = viewProjection * vec4(worldPosition, 1.0);
}
)glsl";

    // LTC lookup tables are from selfshadow/ltc_code; see the bundled license.
    inline constexpr std::string_view fragment = R"glsl(
#version 460 core
in vec3 worldPosition;
uniform sampler2D ltcMatrix;
uniform sampler2D ltcAmplitude;
uniform vec3 cameraPosition;
uniform vec3 lightCenter;
uniform vec2 lightSize;
uniform vec3 lightColor;
uniform vec3 albedo;
uniform float lightIntensity;
uniform float roughness;
uniform float exposure;
uniform int drawLight;
uniform int displayMode;
out vec4 color;
const float PI = 3.14159265359;

float edgeIntegral(vec3 a, vec3 b)
{
    float cosine = clamp(dot(a, b), -0.999999, 0.999999);
    float theta = acos(cosine);
    return cross(a, b).z * theta / max(sin(theta), 0.00001) / (2.0 * PI);
}

float evaluateLTC(mat3 inverseMatrix, vec3 n, vec3 v, vec3 position)
{
    vec3 tangent = v - n * dot(v, n);
    if (dot(tangent, tangent) < 0.000001) tangent = vec3(1, 0, 0);
    tangent = normalize(tangent);
    vec3 bitangent = cross(n, tangent);
    mat3 transform = inverseMatrix * transpose(mat3(tangent, bitangent, n));
    vec3 corners[4] = vec3[4](
        lightCenter + vec3(-lightSize.x, 0, -lightSize.y) * 0.5,
        lightCenter + vec3(lightSize.x, 0, -lightSize.y) * 0.5,
        lightCenter + vec3(lightSize.x, 0, lightSize.y) * 0.5,
        lightCenter + vec3(-lightSize.x, 0, lightSize.y) * 0.5
    );
    // One-sided light faces downward.
    if (position.y >= lightCenter.y) return 0.0;
    vec3 polygon[5];
    int count = 0;
    for (int i = 0; i < 4; ++i)
    {
        vec3 a = transform * (corners[i] - position);
        vec3 b = transform * (corners[(i + 1) % 4] - position);
        bool insideA = a.z > 0.0;
        bool insideB = b.z > 0.0;
        if (insideA) polygon[count++] = a;
        if (insideA != insideB) polygon[count++] = mix(a, b, a.z / (a.z - b.z));
    }
    if (count < 3) return 0.0;
    float sum = 0.0;
    for (int i = 0; i < count; ++i)
    {
        sum += edgeIntegral(normalize(polygon[i]), normalize(polygon[(i + 1) % count]));
    }
    return abs(sum);
}

void main()
{
    if (drawLight != 0)
    {
        color = vec4(vec3(1.0) - exp(-lightColor * lightIntensity * exposure), 1.0);
        return;
    }
    vec3 n = vec3(0, 1, 0);
    vec3 v = normalize(cameraPosition - worldPosition);
    float ndv = clamp(dot(n, v), 0.0, 1.0);
    vec2 lookup = vec2(roughness, sqrt(1.0 - ndv)) * (63.0 / 64.0) + 0.5 / 64.0;
    vec4 m = texture(ltcMatrix, lookup);
    vec4 amplitude = texture(ltcAmplitude, lookup);
    mat3 inverseMatrix = mat3(vec3(m.x, 0, m.y), vec3(0, 1, 0), vec3(m.z, 0, m.w));
    float diffuse = evaluateLTC(mat3(1.0), n, v, worldPosition);
    float specular = evaluateLTC(inverseMatrix, n, v, worldPosition);
    vec3 f0 = vec3(0.04);
    vec3 spec = specular * (f0 * amplitude.x + (1.0 - f0) * amplitude.y);
    vec3 radiance = (albedo * diffuse + spec) * lightColor * lightIntensity;
    if (displayMode == 1) radiance = albedo * diffuse * lightColor * lightIntensity;
    if (displayMode == 2) radiance = spec * lightColor * lightIntensity;
    color = vec4(vec3(1.0) - exp(-max(radiance, vec3(0)) * exposure), 1.0);
}
)glsl";
}

namespace Eugenix
{
    class LearnOpenGLAreaLightsApp final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _program = MakeShaderProgram(LearnAreaLights::vertex, LearnAreaLights::fragment);
            _array.Create();
            loadTable(_matrix, "ltc1.bin");
            loadTable(_amplitude, "ltc2.bin");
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
            if (width() <= 0 || height() <= 0) return;
            const auto viewProjection = glm::perspective(
                glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f
            ) * _camera.CalculateViewMatrix();
            Render::OpenGL::Commands::Viewport(0, 0, width(), height());
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glDepthMask(GL_TRUE);
            glDisable(GL_CULL_FACE);
            glDisable(GL_BLEND);
            glClearColor(0.025f, 0.035f, 0.055f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            _program.Bind();
            _program.SetUniform("viewProjection", viewProjection);
            _program.SetUniform("cameraPosition", _camera.getCameraPosition());
            _program.SetUniform("lightCenter", _lightCenter);
            _program.SetUniform("lightSize", _lightSize);
            _program.SetUniform("lightColor", _lightColor);
            _program.SetUniform("albedo", _albedo);
            _program.SetUniform("lightIntensity", _intensity);
            _program.SetUniform("roughness", _roughness);
            _program.SetUniform("exposure", _exposure);
            _program.SetUniform("displayMode", _mode);
            _program.SetUniform("ltcMatrix", 0);
            _program.SetUniform("ltcAmplitude", 1);
            glBindSampler(0, 0);
            glBindSampler(1, 0);
            glBindTextureUnit(0, _matrix);
            glBindTextureUnit(1, _amplitude);
            _array.Bind();
            _program.SetUniform("drawLight", false);
            Render::OpenGL::Commands::DrawVertices(Render::PrimitiveType::Triangles, 6);
            _program.SetUniform("drawLight", true);
            Render::OpenGL::Commands::DrawVertices(Render::PrimitiveType::Triangles, 6);
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(430, 250), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Area Lights (LTC)");
            const char* modes[] = { "Diffuse + specular", "Diffuse", "Specular" };
            ImGui::Combo("View", &_mode, modes, IM_ARRAYSIZE(modes));
            ImGui::SliderFloat("Roughness", &_roughness, 0.05f, 1.0f);
            ImGui::SliderFloat2("Light size", &_lightSize.x, 0.2f, 6.0f);
            ImGui::SliderFloat3("Light position", &_lightCenter.x, -5.0f, 5.0f);
            ImGui::SliderFloat("Intensity", &_intensity, 0.0f, 20.0f);
            ImGui::SliderFloat("Exposure", &_exposure, 0.1f, 3.0f);
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
        }

        void onCleanup() override
        {
            glDeleteTextures(1, &_matrix);
            glDeleteTextures(1, &_amplitude);
            _array.Destroy();
            _program.Destroy();
        }

    private:
        static std::filesystem::path findAsset(const char* filename)
        {
            auto directory = std::filesystem::current_path();
            while (!directory.empty())
            {
                const auto path = directory / "Sources/OpenGLSandbox/Assets/LearnAreaLights" / filename;
                if (std::filesystem::exists(path)) return path;
                const auto parent = directory.parent_path();
                if (parent == directory) break;
                directory = parent;
            }
            throw std::runtime_error("Cannot find LTC lookup table");
        }

        static void loadTable(GLuint& texture, const char* filename)
        {
            std::array<float, 64 * 64 * 4> data{};
            std::ifstream input(findAsset(filename), std::ios::binary);
            if (!input.read(reinterpret_cast<char*>(data.data()), sizeof(data)))
            {
                throw std::runtime_error("Cannot read LTC lookup table");
            }
            glCreateTextures(GL_TEXTURE_2D, 1, &texture);
            glTextureStorage2D(texture, 1, GL_RGBA32F, 64, 64);
            glTextureSubImage2D(texture, 0, 0, 0, 64, 64, GL_RGBA, GL_FLOAT, data.data());
            glTextureParameteri(texture, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTextureParameteri(texture, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTextureParameteri(texture, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTextureParameteri(texture, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }

        Camera _camera { glm::vec3(0, 5, 9), glm::vec3(0, 1, 0), -90.0f, -23.0f, 4.0f, 0.12f };
        Render::OpenGL::ShaderProgram _program;
        Render::OpenGL::VertexArray _array;
        GLuint _matrix{};
        GLuint _amplitude{};
        glm::vec3 _lightCenter{ 0.0f, 3.0f, 0.0f };
        glm::vec2 _lightSize{ 3.5f, 2.0f };
        glm::vec3 _lightColor{ 1.0f, 0.8f, 0.6f };
        glm::vec3 _albedo{ 0.45f, 0.5f, 0.6f };
        float _roughness{ 0.4f };
        float _intensity{ 6.0f };
        float _exposure{ 1.0f };
        int _mode{};
    };
}
