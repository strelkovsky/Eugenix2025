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

namespace Eugenix::PBRTutorial64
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
uniform sampler2D emissiveMap;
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
    vec3 n = normalize(worldNormal);
    if (useNormalMap != 0)
    {
        vec3 dp1 = dFdx(worldPosition);
        vec3 dp2 = dFdy(worldPosition);
        vec2 duv1 = dFdx(uv);
        vec2 duv2 = dFdy(uv);
        vec3 t = dp1 * duv2.y - dp2 * duv1.y;
        vec3 b = -dp1 * duv2.x + dp2 * duv1.x;
        float scale = inversesqrt(max(max(dot(t, t), dot(b, b)), 0.0000001));
        n = normalize(mat3(t * scale, b * scale, n) * (texture(normalMap, uv).xyz * 2.0 - 1.0));
    }
    vec3 v = normalize(cameraPosition - worldPosition);
    float ndv = max(dot(n, v), 0.0001);
    vec3 f0 = mix(vec3(0.04), albedo, metallic);
    vec3 l = normalize(vec3(-0.6, 0.8, 1.0));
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
    vec3 result = direct + ambient + texture(emissiveMap, uv).rgb;
    if (displayMode == 1) result = albedo;
    if (displayMode == 2) result = vec3(metallic);
    if (displayMode == 3) result = vec3(roughness);
    if (displayMode == 4) result = vec3(ao);
    if (displayMode == 5) result = n * 0.5 + 0.5;
    if (displayMode == 0) result = vec3(1.0) - exp(-result * exposure);
    color = vec4(linearToSRGB(clamp(result, 0.0, 1.0)), 1.0);
}
)glsl";
}

namespace Eugenix
{
    class OGLDevPBR64App final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            const auto directory = findAssets();
            loadModel(directory / "DamagedHelmet.gltf");
            loadTexture(_baseColor, directory / "Default_albedo.jpg", true);
            loadTexture(_metallicRoughness, directory / "Default_metalRoughness.jpg", false);
            loadTexture(_normal, directory / "Default_normal.jpg", false);
            loadTexture(_occlusion, directory / "Default_AO.jpg", false);
            loadTexture(_emissive, directory / "Default_emissive.jpg", true);
            _program = MakeShaderProgram(PBRTutorial64::vertex, PBRTutorial64::fragment);
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_rotate) _angle += deltaTime * 0.3f;
        }

        void onRender() override
        {
            using namespace Render;
            if (width() <= 0 || height() <= 0) return;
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
            _program.SetUniform("metallicFactor", _metallicFactor * _metallicScale);
            _program.SetUniform("roughnessFactor", _roughnessFactor * _roughnessScale);
            _program.SetUniform("lightIntensity", _lightIntensity);
            _program.SetUniform("environmentIntensity", _environmentIntensity);
            _program.SetUniform("exposure", _exposure);
            _program.SetUniform("displayMode", _displayMode);
            _program.SetUniform("useNormalMap", _useNormalMap);
            _baseColor.Bind(0);
            _metallicRoughness.Bind(1);
            _normal.Bind(2);
            _occlusion.Bind(3);
            _emissive.Bind(4);
            _program.SetUniform("baseColorMap", 0);
            _program.SetUniform("metallicRoughnessMap", 1);
            _program.SetUniform("normalMap", 2);
            _program.SetUniform("occlusionMap", 3);
            _program.SetUniform("emissiveMap", 4);
            _array.Bind();
            OpenGL::Commands::DrawIndexed(PrimitiveType::Triangles, _indexCount, DataType::UInt);
            if (framebufferSRGB) glEnable(GL_FRAMEBUFFER_SRGB);
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(410.0f, 285.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 64: PBR and glTF");
            const char* modes[] = { "PBR", "Base color", "Metallic", "Roughness", "Occlusion", "World normal" };
            ImGui::Combo("Display", &_displayMode, modes, IM_ARRAYSIZE(modes));
            ImGui::SliderFloat("Metallic scale", &_metallicScale, 0.0f, 2.0f);
            ImGui::SliderFloat("Roughness scale", &_roughnessScale, 0.0f, 2.0f);
            ImGui::SliderFloat("Direct light", &_lightIntensity, 0.0f, 5.0f);
            ImGui::SliderFloat("Environment", &_environmentIntensity, 0.0f, 5.0f);
            ImGui::SliderFloat("Exposure", &_exposure, 0.1f, 4.0f);
            ImGui::Checkbox("Normal map", &_useNormalMap);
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
            _occlusion.Destroy();
            _emissive.Destroy();
        }

    private:
        static std::filesystem::path findAssets()
        {
            const std::filesystem::path relative = "Sources/OpenGLSandbox/Assets/Tutorial64/DamagedHelmet";
            auto directory = std::filesystem::current_path();
            for (int i = 0; i < 6; ++i)
            {
                if (std::filesystem::exists(directory / relative / "DamagedHelmet.gltf")) return directory / relative;
                if (directory == directory.root_path()) break;
                directory = directory.parent_path();
            }
            throw std::runtime_error("Tutorial 64: DamagedHelmet assets not found; run from the project tree");
        }

        void loadModel(const std::filesystem::path& path)
        {
            using namespace Render;
            Assimp::Importer importer;
            const aiScene* scene = importer.ReadFile(path.string(), aiProcess_Triangulate | aiProcess_GenSmoothNormals | aiProcess_PreTransformVertices | aiProcess_FlipUVs);
            if (!scene || scene->mNumMeshes != 1)
                throw std::runtime_error(std::string("Tutorial 64: cannot import helmet: ") + importer.GetErrorString());
            const aiMesh* mesh = scene->mMeshes[0];
            if (!mesh->HasNormals() || !mesh->HasTextureCoords(0))
                throw std::runtime_error("Tutorial 64: helmet has no normals or UVs");
            const aiMaterial* material = scene->mMaterials[mesh->mMaterialIndex];
            aiColor4D color(1, 1, 1, 1);
            material->Get(AI_MATKEY_BASE_COLOR, color);
            material->Get(AI_MATKEY_METALLIC_FACTOR, _metallicFactor);
            material->Get(AI_MATKEY_ROUGHNESS_FACTOR, _roughnessFactor);
            _baseColorFactor = glm::vec4(color.r, color.g, color.b, color.a);
            std::vector<PBRTutorial64::Vertex> vertices;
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
                if (face.mNumIndices != 3) throw std::runtime_error("Tutorial 64: non-triangle face");
                indices.insert(indices.end(), { face.mIndices[0], face.mIndices[1], face.mIndices[2] });
            }
            _indexCount = static_cast<uint32_t>(indices.size());
            _vertices.Create();
            _vertices.Storage(Core::MakeData(vertices));
            _indices.Create();
            _indices.Storage(Core::MakeData(indices));
            _array.Create();
            _array.AttachVertices(0, _vertices, sizeof(PBRTutorial64::Vertex));
            _array.AttachIndices(_indices);
            _array.Attribute({ 0, 3, DataType::Float, false, offsetof(PBRTutorial64::Vertex, position) });
            _array.Attribute({ 1, 3, DataType::Float, false, offsetof(PBRTutorial64::Vertex, normal) });
            _array.Attribute({ 2, 2, DataType::Float, false, offsetof(PBRTutorial64::Vertex, uv) });
        }

        static void loadTexture(Render::OpenGL::Texture2D& texture, const std::filesystem::path& path, bool srgb)
        {
            Assets::ImageLoader loader;
            const auto image = loader.Load(path.string());
            if (!image.pixels) throw std::runtime_error("Tutorial 64: failed to load " + path.string());
            texture.Create();
            Render::OpenGL::TextureDesc desc;
            desc.colorSpace = srgb ? Render::TextureColorSpace::SRGB : Render::TextureColorSpace::Linear;
            texture.Upload(image, desc);
            glTextureParameteri(texture.NativeHandle(), GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            glTextureParameteri(texture.NativeHandle(), GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTextureParameteri(texture.NativeHandle(), GL_TEXTURE_WRAP_S, GL_REPEAT);
            glTextureParameteri(texture.NativeHandle(), GL_TEXTURE_WRAP_T, GL_REPEAT);
        }

        Camera _camera { glm::vec3(0.0f, 0.0f, 3.7f), glm::vec3(0, 1, 0), -90.0f, 0.0f, 3.0f, 0.12f };
        Render::OpenGL::VertexArray _array;
        Render::OpenGL::Buffer _vertices;
        Render::OpenGL::Buffer _indices;
        Render::OpenGL::ShaderProgram _program;
        Render::OpenGL::Texture2D _baseColor, _metallicRoughness, _normal, _occlusion, _emissive;
        glm::vec4 _baseColorFactor{ 1.0f };
        uint32_t _indexCount{};
        float _metallicFactor{ 1.0f }, _roughnessFactor{ 1.0f };
        float _metallicScale{ 1.0f }, _roughnessScale{ 1.0f };
        float _lightIntensity{ 2.0f }, _environmentIntensity{ 1.0f }, _exposure{ 1.0f };
        float _angle{};
        int _displayMode{};
        bool _useNormalMap{ true }, _rotate{ false };
    };
}
