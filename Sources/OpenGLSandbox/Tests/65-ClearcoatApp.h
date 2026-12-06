#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string_view>
#include <vector>

#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <imgui.h>
#include <glm/gtc/matrix_transform.hpp>

#include "App/SandboxApp.h"
#include "Assets/ImageLoader.h"
#include "Core/Data.h"
#include "Render/OpenGL/Buffer.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/Texture2D.h"
#include "Render/OpenGL/VertexArray.h"
#include "TestUtils.h"

namespace Eugenix::ClearcoatTutorial65
{
    struct Vertex
    {
        glm::vec3 position;
        glm::vec3 normal;
        glm::vec2 uv;
    };

    inline constexpr std::string_view vertex = R"glsl(
#version 460 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 texcoord;
uniform mat4 viewProjection;
uniform mat4 model;
out vec3 worldPosition;
out vec3 worldNormal;
out vec2 uv;

void main()
{
    vec4 world = model * vec4(position, 1.0);
    worldPosition = world.xyz;
    worldNormal = transpose(inverse(mat3(model))) * normal;
    uv = texcoord;
    gl_Position = viewProjection * world;
}
)glsl";

    inline constexpr std::string_view fragment = R"glsl(
#version 460 core
in vec3 worldPosition;
in vec3 worldNormal;
in vec2 uv;
uniform sampler2D baseColorMap;
uniform sampler2D metallicRoughnessMap;
uniform sampler2D normalMap;
uniform sampler2D occlusionMap;
uniform sampler2D clearcoatNormalMap;
uniform float clearcoatFactor;
uniform float clearcoatRoughness;
uniform int useClearcoatNormal;
uniform int splitView;
uniform float screenWidth;
uniform vec4 baseColorFactor;
uniform float metallicFactor;
uniform float roughnessFactor;
uniform vec3 cameraPosition;
uniform float lightIntensity;
uniform float environmentIntensity;
uniform float exposure;
uniform int displayMode;
uniform int useNormalMap;
out vec4 color;
const float PI = 3.14159265359;

vec3 environment(vec3 d)
{
    vec3 sky = mix(vec3(0.06, 0.07, 0.09), vec3(0.35, 0.48, 0.75), smoothstep(-0.15, 0.8, d.y));
    float window = pow(max(dot(d, normalize(vec3(-0.8, 0.6, 0.7))), 0.0), 180.0);
    return sky + vec3(4.0, 3.6, 3.0) * window;
}

float radicalInverse(uint bits)
{
    return float(bitfieldReverse(bits)) * 2.3283064365386963e-10;
}

mat3 basis(vec3 n)
{
    vec3 up = abs(n.z) < 0.999 ? vec3(0, 0, 1) : vec3(1, 0, 0);
    vec3 t = normalize(cross(up, n));
    return mat3(t, cross(n, t), n);
}

vec3 fresnel(float cosTheta, vec3 f0)
{
    return f0 + (1.0 - f0) * pow(1.0 - cosTheta, 5.0);
}

float distribution(float ndh, float roughness)
{
    float a = roughness * roughness;
    float a2 = a * a;
    float d = ndh * ndh * (a2 - 1.0) + 1.0;
    return a2 / max(PI * d * d, 0.000001);
}

float geometryPart(float nd, float roughness)
{
    float k = (roughness + 1.0) * (roughness + 1.0) / 8.0;
    return nd / max(nd * (1.0 - k) + k, 0.00001);
}

vec3 linearToSRGB(vec3 value)
{
    return mix(1.055 * pow(max(value, vec3(0.0)), vec3(1.0 / 2.4)) - 0.055,
               value * 12.92, lessThanEqual(value, vec3(0.0031308)));
}

void main()
{
    vec3 albedo = texture(baseColorMap, uv).rgb * baseColorFactor.rgb;
    vec3 mr = texture(metallicRoughnessMap, uv).rgb;
    float metallic = clamp(mr.b * metallicFactor, 0.0, 1.0);
    float roughness = clamp(mr.g * roughnessFactor, 0.045, 1.0);
    float ao = texture(occlusionMap, uv).r;
    vec3 geometricNormal = normalize(worldNormal);
    vec3 dp1 = dFdx(worldPosition);
    vec3 dp2 = dFdy(worldPosition);
    vec2 duv1 = dFdx(uv);
    vec2 duv2 = dFdy(uv);
    vec3 t = dp1 * duv2.y - dp2 * duv1.y;
    vec3 b = -dp1 * duv2.x + dp2 * duv1.x;
    float scale = inversesqrt(max(max(dot(t, t), dot(b, b)), 0.0000001));
    mat3 tangentFrame = mat3(t * scale, b * scale, geometricNormal);
    vec3 n = geometricNormal;
    if (useNormalMap != 0)
    {
        n = normalize(tangentFrame * (texture(normalMap, uv).xyz * 2.0 - 1.0));
    }
    vec3 coatNormal = geometricNormal;
    if (useClearcoatNormal != 0)
    {
        coatNormal = normalize(tangentFrame * (texture(clearcoatNormalMap, uv).xyz * 2.0 - 1.0));
    }
    vec3 v = normalize(cameraPosition - worldPosition);
    float ndv = max(dot(n, v), 0.0001);
    vec3 f0 = mix(vec3(0.04), albedo, metallic);
    vec3 l = normalize(vec3(0.6, 0.8, 1.0));
    vec3 h = normalize(v + l);
    float ndl = max(dot(n, l), 0.0);
    vec3 f = fresnel(max(dot(v, h), 0.0), f0);
    float d = distribution(max(dot(n, h), 0.0), roughness);
    float g = geometryPart(ndv, roughness) * geometryPart(ndl, roughness);
    vec3 direct = ((1.0 - f) * (1.0 - metallic) * albedo / PI + d * g * f / max(4.0 * ndv * ndl, 0.0001)) * ndl * lightIntensity;

    // Integrate an analytic environment: cosine sampling for diffuse and GGX
    // importance sampling for specular. No prefiltered maps or BRDF LUT needed.
    mat3 frame = basis(n);
    vec3 diffuseIBL = vec3(0.0);
    vec3 specularIBL = vec3(0.0);
    const uint samples = 32u;
    float a = roughness * roughness;
    for (uint i = 0u; i < samples; ++i)
    {
        vec2 xi = vec2((float(i) + 0.5) / float(samples), radicalInverse(i));
        float phi = 2.0 * PI * xi.y;
        vec3 cosineDir = vec3(sqrt(xi.x) * cos(phi), sqrt(xi.x) * sin(phi), sqrt(1.0 - xi.x));
        diffuseIBL += environment(frame * cosineDir);
        float cosTheta = sqrt((1.0 - xi.x) / (1.0 + (a * a - 1.0) * xi.x));
        float sinTheta = sqrt(max(1.0 - cosTheta * cosTheta, 0.0));
        vec3 halfVector = normalize(frame * vec3(sinTheta * cos(phi), sinTheta * sin(phi), cosTheta));
        vec3 sampleLight = reflect(-v, halfVector);
        float sampleNdl = max(dot(n, sampleLight), 0.0);
        float ndh = max(dot(n, halfVector), 0.0001);
        float vdh = max(dot(v, halfVector), 0.0);
        if (sampleNdl > 0.0 && vdh > 0.0)
        {
            float visibility = geometryPart(ndv, roughness) * geometryPart(sampleNdl, roughness) * vdh / max(ndh * ndv, 0.0001);
            specularIBL += environment(sampleLight) * fresnel(vdh, f0) * visibility;
        }
    }
    vec3 ambient = (diffuseIBL / float(samples) * albedo * (1.0 - metallic) * (1.0 - fresnel(ndv, f0)) + specularIBL / float(samples)) * ao * environmentIntensity;
    // KHR_materials_clearcoat layers a dielectric GGX lobe over the base.
    // Fresnel is evaluated using the coat normal and view direction for both
    // the base attenuation and the coating contribution.
    float coatWeight = clamp(clearcoatFactor, 0.0, 1.0);
    if (splitView != 0 && gl_FragCoord.x < screenWidth * 0.5)
    {
        coatWeight = 0.0;
    }
    float coatRoughness = clamp(clearcoatRoughness, 0.045, 1.0);
    float coatNdotV = max(dot(coatNormal, v), 0.0001);
    float coatNdotL = max(dot(coatNormal, l), 0.0);
    float coatFresnel = fresnel(coatNdotV, vec3(0.04)).r;
    float coatD = distribution(max(dot(coatNormal, h), 0.0), coatRoughness);
    float coatG = geometryPart(coatNdotV, coatRoughness) * geometryPart(coatNdotL, coatRoughness);
    float coatDirect = coatD * coatG / max(4.0 * coatNdotV * coatNdotL, 0.0001)
        * coatNdotL * lightIntensity;

    mat3 coatFrame = basis(coatNormal);
    vec3 coatIBL = vec3(0.0);
    float coatAlpha = coatRoughness * coatRoughness;
    for (uint i = 0u; i < samples; ++i)
    {
        vec2 xi = vec2((float(i) + 0.5) / float(samples), radicalInverse(i));
        float phi = 2.0 * PI * xi.y;
        float cosTheta = sqrt((1.0 - xi.x) / (1.0 + (coatAlpha * coatAlpha - 1.0) * xi.x));
        float sinTheta = sqrt(max(1.0 - cosTheta * cosTheta, 0.0));
        vec3 halfVector = normalize(coatFrame * vec3(sinTheta * cos(phi), sinTheta * sin(phi), cosTheta));
        vec3 sampleLight = reflect(-v, halfVector);
        float sampleNdotL = max(dot(coatNormal, sampleLight), 0.0);
        float coatNdotH = max(dot(coatNormal, halfVector), 0.0001);
        float coatVdotH = max(dot(v, halfVector), 0.0);
        if (sampleNdotL > 0.0 && coatVdotH > 0.0)
        {
            float visibility = geometryPart(coatNdotV, coatRoughness)
                * geometryPart(sampleNdotL, coatRoughness) * coatVdotH
                / max(coatNdotH * coatNdotV, 0.0001);
            coatIBL += environment(sampleLight) * visibility;
        }
    }
    vec3 coatLight = vec3(coatDirect) + coatIBL / float(samples) * environmentIntensity * ao;
    vec3 result = (direct + ambient) * (1.0 - coatWeight * coatFresnel)
        + coatLight * coatWeight * coatFresnel;
    if (displayMode == 1) result = n * 0.5 + 0.5;
    if (displayMode == 2) result = coatNormal * 0.5 + 0.5;
    if (displayMode == 3) result = vec3(coatWeight);
    if (displayMode == 4) result = vec3(coatFresnel);
    if (displayMode == 5) result = coatLight * coatWeight * coatFresnel;
    if (displayMode == 0 || displayMode == 5) result = vec3(1.0) - exp(-result * exposure);
    if (splitView != 0 && abs(gl_FragCoord.x - screenWidth * 0.5) < 1.0) result = vec3(1.0);
    color = vec4(linearToSRGB(clamp(result, 0.0, 1.0)), 1.0);
}
)glsl";
}

namespace Eugenix
{
    class OGLDevClearcoat65App final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            const auto directory = findAssets();
            loadModel(directory / "ClearcoatWicker.gltf");
            loadTexture(_baseColor, directory / "wicker_basecolor.png", true);
            loadTexture(_metallicRoughness, directory / "wicker_occlusion-rough-metal.png", false);
            loadTexture(_normal, directory / "wicker_normal.png", false);
            loadTexture(_clearcoatNormal, directory / "clearcoat_normal.png", false);
            _program = MakeShaderProgram(ClearcoatTutorial65::vertex, ClearcoatTutorial65::fragment);
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_rotate)
            {
                _angle += deltaTime * 0.3f;
            }
        }

        void onRender() override
        {
            using namespace Render;
            if (width() <= 0 || height() <= 0)
            {
                return;
            }
            OpenGL::Commands::Viewport(0, 0, width(), height());
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glDepthMask(GL_TRUE);
            glDisable(GL_CULL_FACE);
            glDisable(GL_BLEND);
            const bool framebufferSRGB = glIsEnabled(GL_FRAMEBUFFER_SRGB) == GL_TRUE;
            glDisable(GL_FRAMEBUFFER_SRGB);
            glClearColor(0.055f, 0.065f, 0.085f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            const auto projection = glm::perspective(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f);
            _program.Bind();
            _program.SetUniform("viewProjection", projection * _camera.CalculateViewMatrix());
            _program.SetUniform("model", glm::rotate(glm::mat4(1.0f), _angle, glm::vec3(0, 1, 0)));
            _program.SetUniform("cameraPosition", _camera.getCameraPosition());
            _program.SetUniform("baseColorFactor", _baseColorFactor);
            _program.SetUniform("metallicFactor", _metallicFactor);
            _program.SetUniform("roughnessFactor", _roughnessFactor);
            _program.SetUniform("lightIntensity", _lightIntensity);
            _program.SetUniform("environmentIntensity", _environmentIntensity);
            _program.SetUniform("exposure", _exposure);
            _program.SetUniform("displayMode", _displayMode);
            _program.SetUniform("useNormalMap", _useNormalMap);
            _program.SetUniform("clearcoatFactor", _coatEnabled ? _clearcoatFactor * _coatScale : 0.0f);
            _program.SetUniform("clearcoatRoughness", _coatRoughness);
            _program.SetUniform("useClearcoatNormal", _useClearcoatNormal);
            _program.SetUniform("splitView", _splitView);
            _program.SetUniform("screenWidth", float(width()));
            _baseColor.Bind(0);
            _metallicRoughness.Bind(1);
            _normal.Bind(2);
            _metallicRoughness.Bind(3);
            _clearcoatNormal.Bind(4);
            _program.SetUniform("baseColorMap", 0);
            _program.SetUniform("metallicRoughnessMap", 1);
            _program.SetUniform("normalMap", 2);
            _program.SetUniform("occlusionMap", 3);
            _program.SetUniform("clearcoatNormalMap", 4);
            _array.Bind();
            OpenGL::Commands::DrawIndexed(PrimitiveType::Triangles, _indexCount, DataType::UInt);
            if (framebufferSRGB)
            {
                glEnable(GL_FRAMEBUFFER_SRGB);
            }
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(425.0f, 340.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 65: Clearcoat");
            const char* modes[] = { "Coated material", "Base normal", "Coat normal", "Coat weight", "Coat Fresnel", "Coat light" };
            ImGui::Combo("Display", &_displayMode, modes, IM_ARRAYSIZE(modes));
            ImGui::Checkbox("Enable clearcoat", &_coatEnabled);
            ImGui::Checkbox("Split: no coat | coat", &_splitView);
            ImGui::SliderFloat("Coat intensity", &_coatScale, 0.0f, 1.0f);
            ImGui::SliderFloat("Coat roughness", &_coatRoughness, 0.0f, 1.0f);
            ImGui::SliderFloat("Direct light", &_lightIntensity, 0.0f, 5.0f);
            ImGui::SliderFloat("Environment", &_environmentIntensity, 0.0f, 5.0f);
            ImGui::SliderFloat("Exposure", &_exposure, 0.1f, 4.0f);
            ImGui::Checkbox("Base normal map", &_useNormalMap);
            ImGui::Checkbox("Coat normal map", &_useClearcoatNormal);
            ImGui::Checkbox("Rotate", &_rotate);
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
        }

        void onCleanup() override
        {
            _program.Destroy();
            _array.Destroy();
            _vertices.Destroy();
            _indices.Destroy();
            _baseColor.Destroy();
            _metallicRoughness.Destroy();
            _normal.Destroy();
            _clearcoatNormal.Destroy();
        }

    private:
        static std::filesystem::path findAssets()
        {
            const std::filesystem::path relative = "Sources/OpenGLSandbox/Assets/Tutorial65/ClearcoatWicker";
            auto directory = std::filesystem::current_path();
            for (int i = 0; i < 6; ++i)
            {
                if (std::filesystem::exists(directory / relative / "ClearcoatWicker.gltf"))
                {
                    return directory / relative;
                }
                if (directory == directory.root_path())
                {
                    break;
                }
                directory = directory.parent_path();
            }
            throw std::runtime_error("Tutorial 65: ClearcoatWicker assets not found; run from the project tree");
        }

        void loadModel(const std::filesystem::path& path)
        {
            using namespace Render;
            Assimp::Importer importer;
            const aiScene* scene = importer.ReadFile(path.string(), aiProcess_Triangulate | aiProcess_GenSmoothNormals | aiProcess_PreTransformVertices | aiProcess_FlipUVs);
            if (!scene || scene->mNumMeshes != 1)
            {
                throw std::runtime_error(std::string("Tutorial 65: cannot import wicker: ") + importer.GetErrorString());
            }
            const aiMesh* mesh = scene->mMeshes[0];
            if (!mesh->HasNormals() || !mesh->HasTextureCoords(0))
            {
                throw std::runtime_error("Tutorial 65: wicker has no normals or UVs");
            }
            const aiMaterial* material = scene->mMaterials[mesh->mMaterialIndex];
            aiColor4D color(1, 1, 1, 1);
            material->Get(AI_MATKEY_BASE_COLOR, color);
            material->Get(AI_MATKEY_METALLIC_FACTOR, _metallicFactor);
            material->Get(AI_MATKEY_ROUGHNESS_FACTOR, _roughnessFactor);
            if (material->Get(AI_MATKEY_CLEARCOAT_FACTOR, _clearcoatFactor) != AI_SUCCESS
                || material->Get(AI_MATKEY_CLEARCOAT_ROUGHNESS_FACTOR, _coatRoughness) != AI_SUCCESS)
            {
                throw std::runtime_error("Tutorial 65: Assimp did not import clearcoat factors");
            }
            _baseColorFactor = glm::vec4(color.r, color.g, color.b, color.a);
            std::vector<ClearcoatTutorial65::Vertex> vertices;
            std::vector<uint32_t> indices;
            vertices.reserve(mesh->mNumVertices);
            for (unsigned i = 0; i < mesh->mNumVertices; ++i)
            {
                const auto& p = mesh->mVertices[i];
                const auto& n = mesh->mNormals[i];
                const auto& uv = mesh->mTextureCoords[0][i];
                vertices.push_back({ { p.x, p.y, p.z }, { n.x, n.y, n.z }, { uv.x, uv.y } });
            }
            for (unsigned i = 0; i < mesh->mNumFaces; ++i)
            {
                const auto& face = mesh->mFaces[i];
                if (face.mNumIndices != 3)
                {
                    throw std::runtime_error("Tutorial 65: non-triangle face");
                }
                indices.insert(indices.end(), { face.mIndices[0], face.mIndices[1], face.mIndices[2] });
            }
            _indexCount = static_cast<uint32_t>(indices.size());
            _vertices.Create();
            _vertices.Storage(Core::MakeData(vertices));
            _indices.Create();
            _indices.Storage(Core::MakeData(indices));
            _array.Create();
            _array.AttachVertices(0, _vertices, sizeof(ClearcoatTutorial65::Vertex));
            _array.AttachIndices(_indices);
            _array.Attribute({ 0, 3, DataType::Float, false, offsetof(ClearcoatTutorial65::Vertex, position) });
            _array.Attribute({ 1, 3, DataType::Float, false, offsetof(ClearcoatTutorial65::Vertex, normal) });
            _array.Attribute({ 2, 2, DataType::Float, false, offsetof(ClearcoatTutorial65::Vertex, uv) });
        }

        static void loadTexture(Render::OpenGL::Texture2D& texture, const std::filesystem::path& path, bool srgb)
        {
            Assets::ImageLoader loader;
            const auto image = loader.Load(path.string());
            if (!image.pixels)
            {
                throw std::runtime_error("Tutorial 65: failed to load " + path.string());
            }
            texture.Create();
            Render::OpenGL::TextureDesc desc;
            desc.colorSpace = srgb ? Render::TextureColorSpace::SRGB : Render::TextureColorSpace::Linear;
            texture.Upload(image, desc);
            glTextureParameteri(texture.NativeHandle(), GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            glTextureParameteri(texture.NativeHandle(), GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTextureParameteri(texture.NativeHandle(), GL_TEXTURE_WRAP_S, GL_REPEAT);
            glTextureParameteri(texture.NativeHandle(), GL_TEXTURE_WRAP_T, GL_REPEAT);
        }

        Camera _camera { glm::vec3(0.0f, 0.5f, 1.8f), glm::vec3(0, 1, 0), -90.0f, 0.0f, 3.0f, 0.12f };
        Render::OpenGL::VertexArray _array;
        Render::OpenGL::Buffer _vertices;
        Render::OpenGL::Buffer _indices;
        Render::OpenGL::ShaderProgram _program;
        Render::OpenGL::Texture2D _baseColor, _metallicRoughness, _normal, _clearcoatNormal;
        glm::vec4 _baseColorFactor{ 1.0f };
        uint32_t _indexCount{};
        float _metallicFactor{ 1.0f }, _roughnessFactor{ 1.0f };
        float _lightIntensity{ 2.0f }, _environmentIntensity{ 1.0f }, _exposure{ 1.0f };
        float _clearcoatFactor{};
        float _coatRoughness{};
        float _coatScale{ 1.0f };
        float _angle{};
        int _displayMode{};
        bool _useNormalMap{ true };
        bool _useClearcoatNormal{ true };
        bool _coatEnabled{ true };
        bool _splitView{ false };
        bool _rotate{ false };
    };
}
