#pragma once
#include "Tutorials/RasterLesson.h"
#include <assimp/GltfMaterial.h>
namespace Eugenix::Vulkan::Tutorial
{
    namespace PBRTutorial64
    {
        struct Vertex
        {
            glm::vec3 position;
            glm::vec3 normal;
            glm::vec2 uv;
        };
    } // namespace PBRTutorial64

    class OGLDevPBR64App final : public RasterLesson
    {
      public:
        OGLDevPBR64App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) ProgramParams
        {
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::mat4 model{};
            alignas(16) glm::vec4 baseColorFactor{};
            alignas(16) float metallicFactor{};
            alignas(16) float roughnessFactor{};
            alignas(16) glm::vec3 cameraPosition{};
            alignas(16) float lightIntensity{};
            alignas(16) float environmentIntensity{};
            alignas(16) float exposure{};
            alignas(16) int displayMode{};
            alignas(16) int useNormalMap{};
        };
        Pass<ProgramParams> _program{{"PBRGLTF.vert", "PBRGLTF.frag"}};

      protected:
        Result<> prepareSample() override
        {

            fs::path directory;
            EX_ASSIGN(directory, findAssets());
            EX_TRY(loadModel(directory / "DamagedHelmet.gltf"));
            EX_TRY(loadTexture(_baseColor, directory / "Default_albedo.jpg", true));
            EX_TRY(loadTexture(_metallicRoughness, directory / "Default_metalRoughness.jpg", false));
            EX_TRY(loadTexture(_normal, directory / "Default_normal.jpg", false));
            EX_TRY(loadTexture(_occlusion, directory / "Default_AO.jpg", false));
            EX_TRY(loadTexture(_emissive, directory / "Default_emissive.jpg", true));
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_rotate)
                _angle += deltaTime * 0.3f;
        }

        Result<> drawSample() override
        {

            if (width() <= 0 || height() <= 0)
                return {};

            encodedOutput = true;

            clearColor(0.055f, 0.065f, 0.085f, 1.0f);
            start();
            const auto projection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f);
            use(_program);
            _program.params.viewProjection = projection * _camera.CalculateViewMatrix();
            _program.params.model = glm::rotate(glm::mat4(1.0f), _angle, glm::vec3(0, 1, 0));
            _program.params.cameraPosition = _camera.getCameraPosition();
            _program.params.baseColorFactor = _baseColorFactor;
            _program.params.metallicFactor = _metallicFactor * _metallicScale;
            _program.params.roughnessFactor = _roughnessFactor * _roughnessScale;
            _program.params.lightIntensity = _lightIntensity;
            _program.params.environmentIntensity = _environmentIntensity;
            _program.params.exposure = _exposure;
            _program.params.displayMode = _displayMode;
            _program.params.useNormalMap = _useNormalMap;
            bindings.textures[0] = _baseColor;
            bindings.textures[1] = _metallicRoughness;
            bindings.textures[2] = _normal;
            bindings.textures[3] = _occlusion;
            bindings.textures[4] = _emissive;

            select(_array);
            EX_TRY(indexed(_indexCount));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(410.0f, 285.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 64: PBR and glTF");
            const char* modes[] = {"PBR", "Base color", "Metallic", "Roughness", "Occlusion", "World normal"};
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
            return {};
        }

      private:
        static Result<fs::path> findAssets()
        {
            const std::filesystem::path relative = "Sources/OpenGLSandbox/Assets/Tutorial64/DamagedHelmet";
            std::error_code ec;
            auto directory = fs::current_path(ec);
            if (ec)
                return fail(ErrorKind::Asset, ec.message());
            for (int i = 0; i < 6; ++i)
            {
                if (fileExists(directory / relative / "DamagedHelmet.gltf"))
                    return directory / relative;
                if (directory == directory.root_path())
                    break;
                directory = directory.parent_path();
            }
            return fail(ErrorKind::Asset,
                        "Tutorial 64: DamagedHelmet assets not found; run from the project tree");
        }

        Result<> loadModel(const std::filesystem::path& path)
        {

            Assimp::Importer importer;
            const aiScene* scene =
                importer.ReadFile(path.string(), aiProcess_Triangulate | aiProcess_GenSmoothNormals |
                                                     aiProcess_PreTransformVertices | aiProcess_FlipUVs);
            if (!scene || scene->mNumMeshes != 1)
                return fail(ErrorKind::Asset,
                            std::string("Tutorial 64: cannot import helmet: ") + importer.GetErrorString());
            const aiMesh* mesh = scene->mMeshes[0];
            if (!mesh->HasNormals() || !mesh->HasTextureCoords(0))
                return fail(ErrorKind::Asset, "Tutorial 64: helmet has no normals or UVs");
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
                vertices.push_back({{p.x, p.y, p.z}, {n.x, n.y, n.z}, {uv.x, uv.y}});
            }
            for (unsigned i = 0; i < mesh->mNumFaces; ++i)
            {
                const auto& face = mesh->mFaces[i];
                if (face.mNumIndices != 3)
                    return fail(ErrorKind::Asset, "Tutorial 64: non-triangle face");
                indices.insert(indices.end(), {face.mIndices[0], face.mIndices[1], face.mIndices[2]});
            }
            _indexCount = static_cast<uint32_t>(indices.size());

            EX_ASSIGN(_vertices, upload(vertices));

            EX_ASSIGN(_indices, upload(indices));

            EX_TRY(_array.vertices(0, _vertices, sizeof(PBRTutorial64::Vertex)));
            _array.indices = _indices;
            _array.attribute(0, 3, offsetof(PBRTutorial64::Vertex, position));
            _array.attribute(1, 3, offsetof(PBRTutorial64::Vertex, normal));
            _array.attribute(2, 2, offsetof(PBRTutorial64::Vertex, uv));
            return {};
        }

        Result<> loadTexture(Texture*& texture, const fs::path& path, bool srgb)
        {
            EX_ASSIGN(texture, loadMap(path, srgb, true));
            texture->repeat = true;
            return {};
        }

        Camera _camera{glm::vec3(0.0f, 0.0f, 3.7f), glm::vec3(0, 1, 0), -90.0f, 0.0f, 3.0f, 0.12f};
        Mesh _array;
        Buffer* _vertices{};
        Buffer* _indices{};

        Texture *_baseColor{}, *_metallicRoughness{}, *_normal{}, *_occlusion{}, *_emissive{};
        glm::vec4 _baseColorFactor{1.0f};
        uint32_t _indexCount{};
        float _metallicFactor{1.0f}, _roughnessFactor{1.0f};
        float _metallicScale{1.0f}, _roughnessScale{1.0f};
        float _lightIntensity{2.0f}, _environmentIntensity{1.0f}, _exposure{1.0f};
        float _angle{};
        int _displayMode{};
        bool _useNormalMap{true}, _rotate{false};
    };
} // namespace Eugenix::Vulkan::Tutorial
