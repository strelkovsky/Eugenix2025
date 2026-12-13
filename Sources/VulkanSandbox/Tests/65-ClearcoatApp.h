#pragma once
#include "Tutorials/RasterLesson.h"
#include <assimp/GltfMaterial.h>
namespace Eugenix::Vulkan::Tutorial
{
    namespace ClearcoatTutorial65
    {
        struct Vertex
        {
            glm::vec3 position;
            glm::vec3 normal;
            glm::vec2 uv;
        };
    } // namespace ClearcoatTutorial65

    class OGLDevClearcoat65App final : public RasterLesson
    {
      public:
        OGLDevClearcoat65App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) ProgramParams
        {
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::mat4 model{};
            alignas(16) float clearcoatFactor{};
            alignas(16) float clearcoatRoughness{};
            alignas(16) int useClearcoatNormal{};
            alignas(16) int splitView{};
            alignas(16) float screenWidth{};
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
        Pass<ProgramParams> _program{{"Clearcoat.vert", "Clearcoat.frag"}};

      protected:
        void prepareSample() override
        {

            const auto directory = findAssets();
            loadModel(directory / "ClearcoatWicker.gltf");
            loadTexture(_baseColor, directory / "wicker_basecolor.png", true);
            loadTexture(_metallicRoughness, directory / "wicker_occlusion-rough-metal.png", false);
            loadTexture(_normal, directory / "wicker_normal.png", false);
            loadTexture(_clearcoatNormal, directory / "clearcoat_normal.png", false);
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_rotate)
            {
                _angle += deltaTime * 0.3f;
            }
        }

        void drawSample() override
        {

            if (width() <= 0 || height() <= 0)
            {
                return;
            }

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
            _program.params.metallicFactor = _metallicFactor;
            _program.params.roughnessFactor = _roughnessFactor;
            _program.params.lightIntensity = _lightIntensity;
            _program.params.environmentIntensity = _environmentIntensity;
            _program.params.exposure = _exposure;
            _program.params.displayMode = _displayMode;
            _program.params.useNormalMap = _useNormalMap;
            _program.params.clearcoatFactor = _coatEnabled ? _clearcoatFactor * _coatScale : 0.0f;
            _program.params.clearcoatRoughness = _coatRoughness;
            _program.params.useClearcoatNormal = _useClearcoatNormal;
            _program.params.splitView = _splitView;
            _program.params.screenWidth = float(width());
            bindings.textures[0] = _baseColor;
            bindings.textures[1] = _metallicRoughness;
            bindings.textures[2] = _normal;
            bindings.textures[3] = _metallicRoughness;
            bindings.textures[4] = _clearcoatNormal;

            select(_array);
            indexed(_indexCount);

            end();
        }

        void drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(425.0f, 340.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 65: Clearcoat");
            const char* modes[] = {"Coated material", "Base normal",  "Coat normal",
                                   "Coat weight",     "Coat Fresnel", "Coat light"};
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
            throw std::runtime_error(
                "Tutorial 65: ClearcoatWicker assets not found; run from the project tree");
        }

        void loadModel(const std::filesystem::path& path)
        {

            Assimp::Importer importer;
            const aiScene* scene =
                importer.ReadFile(path.string(), aiProcess_Triangulate | aiProcess_GenSmoothNormals |
                                                     aiProcess_PreTransformVertices | aiProcess_FlipUVs);
            if (!scene || scene->mNumMeshes != 1)
            {
                throw std::runtime_error(std::string("Tutorial 65: cannot import wicker: ") +
                                         importer.GetErrorString());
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
            if (material->Get(AI_MATKEY_CLEARCOAT_FACTOR, _clearcoatFactor) != AI_SUCCESS ||
                material->Get(AI_MATKEY_CLEARCOAT_ROUGHNESS_FACTOR, _coatRoughness) != AI_SUCCESS)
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
                vertices.push_back({{p.x, p.y, p.z}, {n.x, n.y, n.z}, {uv.x, uv.y}});
            }
            for (unsigned i = 0; i < mesh->mNumFaces; ++i)
            {
                const auto& face = mesh->mFaces[i];
                if (face.mNumIndices != 3)
                {
                    throw std::runtime_error("Tutorial 65: non-triangle face");
                }
                indices.insert(indices.end(), {face.mIndices[0], face.mIndices[1], face.mIndices[2]});
            }
            _indexCount = static_cast<uint32_t>(indices.size());

            _vertices = upload(vertices);

            _indices = upload(indices);

            _array.vertices(0, _vertices, sizeof(ClearcoatTutorial65::Vertex));
            _array.indices = _indices;
            _array.attribute(0, 3, offsetof(ClearcoatTutorial65::Vertex, position));
            _array.attribute(1, 3, offsetof(ClearcoatTutorial65::Vertex, normal));
            _array.attribute(2, 2, offsetof(ClearcoatTutorial65::Vertex, uv));
        }

        void loadTexture(Texture*& texture, const fs::path& path, bool srgb)
        {
            texture = loadMap(path, srgb, true);
            texture->repeat = true;
        }

        Camera _camera{glm::vec3(0.0f, 0.5f, 1.8f), glm::vec3(0, 1, 0), -90.0f, 0.0f, 3.0f, 0.12f};
        Mesh _array;
        Buffer* _vertices{};
        Buffer* _indices{};

        Texture *_baseColor{}, *_metallicRoughness{}, *_normal{}, *_clearcoatNormal{};
        glm::vec4 _baseColorFactor{1.0f};
        uint32_t _indexCount{};
        float _metallicFactor{1.0f}, _roughnessFactor{1.0f};
        float _lightIntensity{2.0f}, _environmentIntensity{1.0f}, _exposure{1.0f};
        float _clearcoatFactor{};
        float _coatRoughness{};
        float _coatScale{1.0f};
        float _angle{};
        int _displayMode{};
        bool _useNormalMap{true};
        bool _useClearcoatNormal{true};
        bool _coatEnabled{true};
        bool _splitView{false};
        bool _rotate{false};
    };
} // namespace Eugenix::Vulkan::Tutorial
