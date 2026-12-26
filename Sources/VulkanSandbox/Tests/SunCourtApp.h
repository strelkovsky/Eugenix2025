#pragma once

#include "Tutorials/SceneRenderer.h"

namespace Eugenix::Vulkan::Tutorial
{
    class SunCourtApp final : public RasterLesson
    {
      public:
        SunCourtApp(const char* title, int frames) : RasterLesson(title, frames)
        {
            _config.window = {title, 1440, 900};
            _config.vulkan.demoteToHelper = true;
            _reload.bistro = true;
            uniformBytesPerDraw = sizeof(SceneRenderer::Params);
        }

      private:
        enum Finish : uint32_t
        {
            Limestone, Sandstone, Clay, Slate, Brass, Enamel, Copper
        };

        using Pixel = std::array<uint8_t, 4>;

        Result<Texture*> solid(Pixel pixel, bool srgb = false)
        {
            return pixels(1, 1, srgb ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM,
                          pixel.data(), pixel.size());
        }

        Result<> prepareSample() override
        {
            // sRGB albedo, perceptual roughness and metallic.
            struct FinishData
            {
                Pixel color;
                uint8_t roughness, metallic;
            };
            constexpr FinishData palette[] = {
                {{240, 217, 180, 255}, 179, 0}, {{200, 145, 105, 255}, 186, 0},
                {{181, 73, 43, 255}, 158, 0},   {{39, 45, 54, 255}, 123, 0},
                {{249, 191, 96, 255}, 65, 245}, {{18, 106, 115, 255}, 51, 15},
                {{245, 129, 78, 255}, 59, 230},
            };
            Texture* normal{};
            EX_ASSIGN(normal, solid({128, 128, 255, 255}));
            std::vector<SceneMaterial> materials;
            for (const auto& finish : palette)
            {
                SceneMaterial m{};
                m.normal = normal;
                EX_ASSIGN(m.albedo, solid(finish.color, true));
                EX_ASSIGN(m.properties, solid({255, finish.roughness, finish.metallic, 255}));
                materials.push_back(m);
            }

            const auto box = Geometry::CreateBox();
            const auto sphere = Geometry::CreateSphere(96, 48);
            if (!box || !sphere)
                return fail(ErrorKind::Asset, "Could not create courtyard geometry");

            std::vector<SceneObject> objects;
            const auto block = [&](Finish finish, vec3 center, vec3 size, mat4 frame = mat4(1))
            {
                objects.push_back({&*box, finish, scale(translate(frame, center), size)});
            };
            const auto orb = [&](Finish finish, vec3 center, float radius)
            {
                objects.push_back({&*sphere, finish, scale(translate(mat4(1), center), vec3(radius))});
            };
            block(Slate, {0, -.16f, 0}, {24, .24f, 24});
            for (int z = -7; z <= 7; ++z)
                for (int x = -7; x <= 7; ++x)
                {
                    const bool border = std::max(std::abs(x), std::abs(z)) == 4;
                    const auto tile = border ? Enamel : ((x + z) % 2 ? Sandstone : Limestone);
                    block(tile, {1.25f * x, -.05f, 1.25f * z}, {1.235f, .1f, 1.235f});
                }

            // A tapered stone follows the radial seams without overlapping its neighbours.
            constexpr int segments = 23;
            const auto angle = pi<float>() / segments;
            const float taper = std::tan(.5f * angle);
            auto stone = *box;
            for (auto& vertex : stone.vertices)
            {
                vertex.position.x *= 2.f * (1.75f + .5f * vertex.position.y) * taper;
                if (vertex.normal.x != 0.f)
                    vertex.normal = normalize(vec3(vertex.normal.x, -taper, 0));
            }

            for (int side : {-1, 0, 1})
            {
                const auto frame = rotate(mat4(1), half_pi<float>() * float(side), vec3(0, 1, 0));
                block(Clay, {0, 5.13f, -6}, {12, .58f, .9f}, frame);
                block(Limestone, {0, 5.49f, -6}, {12, .14f, 1.08f}, frame);
                for (int col = -1; col <= 1; ++col)
                {
                    const auto center = translate(frame, {4.f * col, 2.85f, -6});
                    for (int j = 0; j < segments; ++j)
                    {
                        const auto arch = rotate(center, (j - segments / 2) * angle, vec3(0, 0, 1));
                        const auto pose = scale(translate(arch, {0, 1.75f, 0}), vec3(1, .5f, .9f));
                        objects.push_back({&stone, j == segments / 2 ? Limestone : Clay, pose});
                    }
                }
                for (int j = 0; j <= 3; ++j)
                {
                    if (side && j == (side < 0 ? 0 : 3))
                        continue; // Shared corner column.
                    const float x = 4.f * j - 6;
                    block(Limestone, {x, 1.43f, -6}, {1, 2.86f, 1}, frame);
                    block(Sandstone, {x, .21f, -6}, {1.22f, .42f, 1.22f}, frame);
                    block(Brass, {x, 2.56f, -6}, {1.07f, .08f, 1.07f}, frame);
                    block(Sandstone, {x, 2.75f, -6}, {1.18f, .21f, 1.18f}, frame);
                }
            }

            for (int j = -1; j <= 1; ++j)
            {
                const float x = 2.9f * j, z = j ? -1.45f : 0.f;
                const float h = j ? .88f : 1.22f;
                const float radius = j ? .75f : 1.08f;
                block(Slate, {x, .1f, z}, {2.1f, .2f, 2.1f});
                block(Brass, {x, .23f, z}, {1.89f, .06f, 1.89f});
                block(Enamel, {x, h * .5f + .13f, z}, {1.75f, h - .26f, 1.75f});
                block(Brass, {x, h + .04f, z}, {1.85f, .08f, 1.85f});
                orb(j < 0 ? Copper : j > 0 ? Enamel : Brass, {x, h + .08f + radius, z}, radius);
            }

            EX_TRY(_renderer.upload(*this, _scene, objects, std::move(materials)));
            EX_ASSIGN(_shadow, texture({2048, 2048}, VK_FORMAT_D32_SFLOAT));
            return {};
        }

        void update(float dt) override
        {
            moveCamera(_camera, dt);
        }

        Result<> drawSample() override
        {
            const auto projection = perspectiveNO(radians(50.f), float(width()) / height(), .08f, 100.f);
            const SceneView view{.stableVP = projection * _camera.CalculateViewMatrix(),
                                 .eye = _camera.getCameraPosition(),
                                 .sphereFrustum = _spheres,
                                 .byMaterial = _groups};
            const vec3 direction = normalize(vec3(cos(radians(_azimuth)), _height, sin(radians(_azimuth))));
            const vec3 center(0, 1, 0);
            const auto light = glm::orthoRH(-16.f, 16.f, -16.f, 16.f, .1f, 60.f) *
                               lookAtRH(center + direction * 30.f, center, vec3(0, 1, 0));
            clearColor(0, 0, 0, 0);
            return _renderer.forward(*this, _scene, view, {direction, light}, _shadow, _draws);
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
            if (ImGui::Begin("Sun Court", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
            {
                ImGui::Text("%zu objects  /  %zu materials", _scene.primitives.size(), _scene.materials.size());
                ImGui::Text("%u draws  /  %u triangles", _draws.draws, _draws.triangles);
                ImGui::SliderFloat("Sun azimuth", &_azimuth, -180.f, 180.f);
                ImGui::SliderFloat("Sun height", &_height, .15f, 2.f);
                ImGui::SliderFloat("Exposure", &_exposure, .2f, 2.5f);
                ImGui::Checkbox("Cull by material", &_groups);
                ImGui::Checkbox("Sphere bounds", &_spheres);
                ImGui::TextDisabled("WASD + right mouse button");
            }
            ImGui::End();
            return {};
        }

        SceneRenderer _renderer;
        StaticScene _scene;
        SceneDrawStats _draws;
        Texture* _shadow{};
        Camera _camera{{2.35f, 2.65f, 8.7f}, {0, 1, 0}, -105.f, -8.f, 5.f, .12f};
        float _azimuth = 145.f, _height = .83f, _exposure = .81f;
        bool _groups{}, _spheres{};
    };
} // namespace Eugenix::Vulkan::Tutorial
