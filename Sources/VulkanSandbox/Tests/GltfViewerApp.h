#pragma once

#include "Tutorials/GltfScene.h"

namespace Eugenix::Vulkan::Tutorial
{
    class GltfViewerApp final : public RasterLesson
    {
      public:
        GltfViewerApp(const char* title, int frames, fs::path file = {}) : RasterLesson(title, frames),
            _file(file.empty() ? fs::path(TUTORIAL_ASSETS) / "Tutorial64/DamagedHelmet/DamagedHelmet.gltf"
                               : std::move(file))
        {
            _config.window = {title, 1440, 900};
            _config.vulkan.demoteToHelper = true;
            _reload.bistro = true;
            maxDraws = 4096;
            uniformBytesPerDraw = sizeof(SceneRenderer::Params);
        }

      private:
        Result<> prepareSample() override
        {
            auto scene = Assets::Gltf::Load(_file);
            if (!scene)
                return fail(ErrorKind::Asset, _file.string() + ": " + scene.error());

            // Fit only in the viewer. The importer keeps original units, node transforms and pivots.
            std::optional<Geometry::MeshBounds> bounds;
            for (const auto& instance : scene->instances)
            {
                const auto& matrix = scene->nodes[instance.node].world;
                const auto part = Geometry::ComputeBounds(scene->meshes[instance.mesh].vertices,
                    [&](const Geometry::Vertex& v) { return vec3(matrix * vec4(v.position, 1.f)); });
                if (!part)
                    return fail(ErrorKind::Asset, "Invalid transformed glTF geometry");
                bounds = bounds ? Geometry::MergeBounds(*bounds, *part) : part;
                if (!bounds)
                    return fail(ErrorKind::Asset, "Invalid glTF scene bounds");
            }
            if (!bounds || !(length(bounds->box.extents) > 0.f))
                return fail(ErrorKind::Asset, "Empty glTF scene bounds");

            const auto fit = 2.f / length(bounds->box.extents);
            const auto root = translate(scale(mat4(1), vec3(fit)), -bounds->box.center);
            _extents = bounds->box.extents * fit;
            _camera = initialCamera();

            EX_TRY(_renderer.uploadGltf(*this, _scene, *scene, root));
            EX_ASSIGN(_shadow, texture({2048, 2048}, VK_FORMAT_D32_SFLOAT));

            _nodes = scene->nodes.size();
            _meshes = scene->meshes.size();
            _images = scene->images.size();
            std::printf("glTF scene | %zu nodes | %zu meshes | %zu instances | %zu materials | %zu images\n",
                        _nodes, _meshes, _scene.primitives.size(), _scene.materials.size(), _images);
            return {};
        }

        void update(float dt) override
        {
            moveCamera(_camera, dt);
        }

        Result<> drawSample() override
        {
            const auto projection = perspectiveNO(radians(verticalFov), float(width()) / height(), .02f, 100.f);
            const SceneView view{.stableVP = projection * _camera.CalculateViewMatrix(),
                                 .eye = _camera.getCameraPosition()};
            const auto angle = radians(_azimuth);
            const auto sun = normalize(vec3(cos(angle), _elevation, sin(angle)));
            const auto light = glm::orthoRH(-2.2f, 2.2f, -2.2f, 2.2f, .1f, 10.f) *
                               lookAtRH(sun * 5.f, vec3(0), vec3(0, 1, 0));
            clearColor(0, 0, 0, 0);
            return _renderer.forward(*this, _scene, view, {sun, light}, _shadow, _draws);
        }

        Result<> present() override
        {
            Push push;
            push.params.x = _exposure;
            return fullscreen("BistroScenePresent.frag", {.textures = {result}}, push);
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos({16, 16}, ImGuiCond_FirstUseEver);
            if (ImGui::Begin("glTF Viewer", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
            {
                ImGui::TextUnformatted(_file.filename().string().c_str());
                ImGui::Text("%zu nodes  /  %zu meshes  /  %zu instances", _nodes, _meshes, _scene.primitives.size());
                ImGui::Text("%zu materials  /  %zu images", _scene.materials.size(), _images);
                ImGui::Text("%u draws  /  %u triangles", _draws.draws, _draws.triangles);
                ImGui::SliderFloat("Sun azimuth", &_azimuth, -180.f, 180.f);
                ImGui::SliderFloat("Sun height", &_elevation, .1f, 2.f);
                ImGui::SliderFloat("Exposure", &_exposure, .2f, 3.f);
                if (ImGui::Button("Reset camera"))
                    _camera = initialCamera();
                ImGui::TextDisabled("WASD + right mouse button");
            }
            ImGui::End();
            return {};
        }

        Camera initialCamera() const
        {
            // Fit the near side of the bounding box, including tall objects and portrait windows.
            const float aspect = float(width()) / height();
            const auto halfHeight = std::max(_extents.y, _extents.x / aspect);
            const auto distance = _extents.z + 1.08f * halfHeight / std::tan(radians(verticalFov * .5f));
            return {{0, 0, std::max(4.65f, distance)}, {0, 1, 0}, -90.f, 0.f, 2.f, .12f};
        }

        fs::path _file;
        SceneRenderer _renderer{SceneRenderer::Materials::Gltf};
        StaticScene _scene;
        SceneDrawStats _draws;
        Texture* _shadow{};
        size_t _nodes{}, _meshes{}, _images{};
        static constexpr float verticalFov = 42.f;
        vec3 _extents{};
        Camera _camera;
        float _azimuth = 125.f, _elevation = .72f, _exposure = 1.f;
    };
} // namespace Eugenix::Vulkan::Tutorial
