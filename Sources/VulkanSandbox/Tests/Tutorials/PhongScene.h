#pragma once
#include "RasterLesson.h"
#include "SandboxCommon/Camera/OGLDevController.h"

namespace Eugenix::Vulkan::Tutorial
{
    class PhongScene : public RasterLesson
    {
      protected:
        PhongScene(const char* title, int frames, vec3 eye, bool spots)
            : RasterLesson(title, frames), _camera(eye)
        {
            _config.window = {title, 1920, 1080};
            _lighting.program.cull = VK_CULL_MODE_BACK_BIT;
            _lighting.params.spots = spots;
            _lighting.params.attenuation[0] = {.2f, 0, 0, 0};
            _lighting.params.attenuation[1] = {0, .2f, 0, 0};
        }
        struct alignas(16) LightingParams
        {
            alignas(16) glm::mat4 world{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) int animated{};
            alignas(16) glm::vec3 ambient{};
            alignas(16) glm::vec3 diffuse{};
            alignas(16) glm::vec3 specular{};
            alignas(16) int useExponent{};
            alignas(16) glm::vec3 eye{};
            alignas(16) glm::vec3 forward{};
            alignas(16) int lightMode{};
            alignas(16) int showNormals{};
            alignas(16) int spots{};
            alignas(16) glm::vec4 points[2]{};
            alignas(16) glm::vec4 attenuation[2]{};
        };
        Pass<LightingParams> _lighting{{"OGLDevAppBase_lighting.vert", "OGLDevAppBase_lighting.frag"}};

        struct Part
        {
            uint32_t first, count;
            vec3 ambient, diffuse, specular;
            Texture *base, *exponent;
        };
        struct Actor
        {
            Model model;
            Buffer* geometry{};
            Buffer* joints{};
            std::vector<Part> parts;
        };
        Eugenix::Scene::Camera _camera;
        Sandbox::OGLDevController _controller;
        bool _animateLights = true;
        int _lightMode{};
        bool _showNormals{};
        float _time{};
        void update(float dt) override
        {
            auto& io = ImGui::GetIO();
            if (!io.WantCaptureKeyboard)
            {
                _controller.ProcessKeyboard(_window.GetGLFWWindow(), _camera, dt);
                auto pressed = [](ImGuiKey key) { return ImGui::IsKeyPressed(key, false); };
                for (auto& coefficient : _lighting.params.attenuation)
                {
                    coefficient.x = std::max(
                        0.f, coefficient.x + 0.01f * (int(pressed(ImGuiKey_1)) - int(pressed(ImGuiKey_2))));
                    coefficient.y = std::max(
                        0.f, coefficient.y + 0.01f * (int(pressed(ImGuiKey_3)) - int(pressed(ImGuiKey_4))));
                }
                if (_lighting.params.spots)
                {
                    if (pressed(ImGuiKey_5))
                        _lightMode = (_lightMode + 1) % 4;
                    if (pressed(ImGuiKey_6))
                        _showNormals = !_showNormals;
                    if (pressed(ImGuiKey_7))
                    {
                        _camera = Eugenix::Scene::Camera(vec3(-1, .6f, 3));
                        _controller.ResetMouseTracking();
                    }
                    if (pressed(ImGuiKey_8))
                        _animateLights = !_animateLights;
                }
            }
            if (io.WantCaptureMouse || !ImGui::IsMousePosValid())
                _controller.ResetMouseTracking();
            else
                _controller.ProcessMouse(_camera, io.MousePos.x, io.MousePos.y);
            if (_animateLights)
                _time += dt;
        }
        void startScene()
        {
            clearColor(.3f, .3f, .3f, 1);
            start();
            use(_lighting);
            auto& p = _lighting.params;
            p.eye = _camera.Position();
            p.forward = _camera.Forward();
            p.viewProjection =
                perspectiveNO(radians(45.f), float(width()) / height(), .1f, 100.f) * _camera.View();
            p.lightMode = _lightMode;
            p.showNormals = _showNormals;
            const float y = 4.f + 4.f * std::sin(_time);
            p.points[0] = {-2.5f, y, 0, .5f};
            p.points[1] = {2.5f, y, 0, 0};
        }
        Result<> load(Actor& actor, const fs::path& filename, bool animated = false)
        {
            auto path = fs::path(SANDBOX_ASSETS) / "Models" / filename;
            auto dataResult = actor.model.load(path, animated, false);
            if (!dataResult)
                return std::unexpected(std::move(dataResult.error()));
            auto data = std::move(*dataResult);
            EX_ASSIGN(actor.geometry, mesh(data));
            if (animated)
            {
                if (actor.model.pose.empty())
                    return fail(ErrorKind::Asset, "Missing skeletal joints");
                EX_ASSIGN(actor.joints, frameStorage(actor.model.pose.size() * sizeof(mat4)));
            }
            if (!_white)
            {
                const uint32_t white = 0xffffffff;
                EX_ASSIGN(_white, pixels(1, 1, VK_FORMAT_R8G8B8A8_UNORM, &white, 4));
                mat4 identity(1);
                EX_ASSIGN(_identity, storage(sizeof(mat4), &identity));
            }
            uint32_t first = 0;
            auto scene = actor.model.source;
            for (unsigned i = 0; i < scene->mNumMeshes; ++i)
            {
                auto& source = *scene->mMeshes[i];
                const auto& material = *scene->mMaterials[source.mMaterialIndex];
                auto readColor = [&](const char* key, unsigned type, unsigned index)
                {
                    aiColor3D value(1, 1, 1);
                    material.Get(key, type, index, value);
                    return vec3(value.r, value.g, value.b);
                };
                auto readMap = [&](aiTextureType type, bool srgb) -> Result<Texture*>
                {
                    aiString file;
                    if (material.GetTexture(type, 0, &file) != AI_SUCCESS)
                        return nullptr;
                    auto image = path.parent_path() / file.C_Str();
                    if (!fileExists(image))
                        image = path.parent_path() / image.filename();
                    auto& map = _cache[{image.lexically_normal(), srgb}];
                    if (!map)
                    {
                        EX_ASSIGN(map, loadMap(image, srgb));
                        map->repeat = true;
                    }
                    return map;
                };
                uint32_t count = 0;
                for (unsigned j = 0; j < source.mNumFaces; ++j)
                    if (source.mFaces[j].mNumIndices == 3)
                        count += 3;
                Texture *diffuse{}, *shininess{};
                EX_ASSIGN(diffuse, readMap(aiTextureType_DIFFUSE, true));
                EX_ASSIGN(shininess, readMap(aiTextureType_SHININESS, false));
                actor.parts.push_back({first, count, readColor(AI_MATKEY_COLOR_AMBIENT),
                                       readColor(AI_MATKEY_COLOR_DIFFUSE),
                                       readColor(AI_MATKEY_COLOR_SPECULAR), diffuse, shininess});
                first += count;
            }
            return {};
        }
        Result<> renderMesh(Actor& actor, vec3 position, vec3 rotation, float factor)
        {
            auto& p = _lighting.params;
            auto world = translate(mat4(1), position);
            world = rotate(world, rotation.x, vec3(1, 0, 0));
            world = rotate(world, rotation.y, vec3(0, 1, 0));
            world = rotate(world, rotation.z, vec3(0, 0, 1));
            p.world = scale(world, vec3(factor));
            p.animated = actor.joints != nullptr;
            if (actor.joints)
            {
                actor.model.animate(elapsed);
                EX_TRY(actor.joints->write(actor.model.pose.data(), actor.model.pose.size() * sizeof(mat4)));
            }
            bindings.vertices = actor.geometry;
            bindings.instances = actor.joints ? actor.joints : _identity;
            for (auto& part : actor.parts)
            {
                p.ambient = part.ambient;
                p.diffuse = part.diffuse;
                p.specular = part.specular;
                p.useExponent = part.exponent != nullptr;
                bindings.textures = {part.base ? part.base : _white, part.exponent ? part.exponent : _white};
                EX_TRY(vertices(part.count, 1, part.first));
            }
            return {};
        }

      private:
        std::map<std::pair<fs::path, bool>, Texture*> _cache;
        Texture* _white{};
        Buffer* _identity{};
    };
} // namespace Eugenix::Vulkan::Tutorial
