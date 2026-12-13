#pragma once

#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{
    class DebugDrawApp final : public RasterLesson
    {
      public:
        DebugDrawApp(const char* title, int frames) : RasterLesson(title, frames)
        {
            _config.window = {title, 1440, 900};
        }

      private:
        struct Object
        {
            mat4 viewProjection{1}, model{1};
            vec4 color{.20f, .52f, .82f, 1};
        };
        Pass<Object> solid{{"GLMCamera_objectProgram.vert", "GLMCamera_objectProgram.frag"}};
        DebugDraw debugDraw;
        static Camera home()
        {
            return Camera({4.3f, 5.25f, 10.6f}, {0, 1, 0}, -115.f, -19.f, 4, .12f);
        }
        Camera camera = home();
        bool showPanel = true, showGrid = true, showBounds = true, showAxes = true, showPrimitives = true;
        bool showFrustum = true, showBasis = true, showLights = true, showSkeleton = true;
        bool overlay = false, animate = true;
        float time = .35f, vectorLength = .27f;
        size_t testedCount{}, overlayCount{};

        Result<> prepareSample() override
        {
            encodedOutput = true;
            clearColor(.046f, .068f, .105f, 1);
            return {};
        }

        void update(float dt) override
        {
            if (ImGui::IsKeyPressed(ImGuiKey_F1, false))
                showPanel = !showPanel;
            if (ImGui::IsKeyPressed(ImGuiKey_F2, false))
                overlay = !overlay;
            if (getKeys()[GLFW_KEY_R])
                camera = home();
            camera.keyControl(getKeys(), dt);
            camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (animate)
                time += dt;
        }

        Result<> drawGui() override
        {
            if (!showPanel)
                return {};
            ImGui::SetNextWindowPos({16, 16}, ImGuiCond_FirstUseEver);
            ImGui::SetNextWindowSize({248, 0}, ImGuiCond_Always);
            ImGui::SetNextWindowSizeConstraints({248, 90},
                                                {248, std::max(90.f, ImGui::GetIO().DisplaySize.y - 32)});
            ImGui::SetNextWindowBgAlpha(.93f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {14, 13});
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {8, 7});
            ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 7);
            if (ImGui::Begin("Debug Draw", &showPanel,
                             ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse))
            {
                ImGui::TextColored({.54f, .85f, 1, 1}, "%zu lines", testedCount + overlayCount);
                ImGui::TextDisabled("%zu tested   %zu overlay", testedCount, overlayCount);
                ImGui::Separator();
                ImGui::Checkbox("Grid", &showGrid);
                ImGui::Checkbox("Local axes", &showAxes);
                ImGui::Checkbox("AABB and OBB", &showBounds);
                ImGui::Checkbox("Wire primitives", &showPrimitives);
                ImGui::Checkbox("Camera frustum", &showFrustum);
                ImGui::Checkbox("Lights", &showLights);
                ImGui::Checkbox("Skeleton", &showSkeleton);
                ImGui::Checkbox("Normals and tangents", &showBasis);
                if (showBasis)
                {
                    ImGui::SetNextItemWidth(130);
                    ImGui::SliderFloat("Length", &vectorLength, .05f, .75f, "%.2f");
                }
                ImGui::Separator();
                ImGui::Checkbox("Draw on top  [F2]", &overlay);
                ImGui::Checkbox("Animate", &animate);
                if (ImGui::Button("Reset camera  [R]", {-1, 0}))
                    camera = home();
                ImGui::TextDisabled("WASD / Q E   Move");
                ImGui::TextDisabled("Right drag   Look");
                ImGui::TextDisabled("F1   Controls   F3   Stats");
            }
            ImGui::End();
            ImGui::PopStyleVar(3);
            return {};
        }

        void boundsAndBasis(const mat4& model)
        {
            if (showBounds)
            {
                const vec3 center(model[3]);
                const vec3 half =
                    .5f * (glm::abs(vec3(model[0])) + glm::abs(vec3(model[1])) + glm::abs(vec3(model[2])));
                debugDraw.AABB(center - half, center + half, Color::Yellow);
                debugDraw.OBB(model, vec3(.503f), Color::Cyan);
            }
            if (showBasis)
            {
                const mat3 linear(model), normalMatrix = transpose(inverse(linear));
                for (int i = 0; i < 3; ++i)
                {
                    const vec3 n = mat3(1)[i], u = mat3(1)[(i + 1) % 3], v = cross(n, u);
                    for (float sign : {-1.f, 1.f})
                        for (float x : {-.24f, .24f})
                            for (float y : {-.24f, .24f})
                            {
                                const vec3 point(model * vec4(sign * n * .502f + x * u + y * v, 1));
                                debugDraw.Basis(point, normalMatrix * (sign * n), linear * u, vectorLength);
                            }
                }
            }
            if (showAxes)
            {
                // Keep the pivot readable through the solid box.
                debugDraw.SetDepth(DebugDraw::Depth::Overlay);
                debugDraw.Axes(model, 1.55f);
            }
        }

        void pose()
        {
            // Joint endpoints are computed from the parent and fixed-length limb vectors.
            const vec3 hip(3.85f, 1.15f, .7f);
            const vec3 chest = hip + vec3(0, .82f, 0);
            std::array<vec3, 16> joints{};
            joints[0] = hip;
            joints[1] = chest;
            joints[2] = chest + vec3(0, .28f, 0);
            joints[3] = joints[2] + vec3(0, .21f, 0);
            const int parents[] = {-1, 0, 1, 2, 1, 4, 5, 1, 7, 8, 0, 10, 11, 0, 13, 14};
            for (int side = 0; side < 2; ++side)
            {
                const float sign = side ? 1.f : -1.f;
                const int arm = 4 + 3 * side, leg = 10 + 3 * side;
                joints[arm] = chest + vec3(sign * .32f, 0, 0);
                joints[arm + 1] = joints[arm] + vec3(sign * .4f, side ? .22f : -.28f, 0);
                const float angle = side ? .4f * std::sin(time * 2.7f) : .32f;
                joints[arm + 2] = joints[arm + 1] + .45f * vec3(std::sin(angle), sign * std::cos(angle), 0);
                joints[leg] = hip + vec3(sign * .18f, 0, 0);
                joints[leg + 1] = joints[leg] + vec3(sign * .12f, -.54f, .08f);
                joints[leg + 2] = joints[leg + 1] + vec3(sign * .11f, -.55f, -.08f);
            }
            const vec3 mint{.32f, 1, .71f};
            debugDraw.Skeleton(joints, parents, mint, .045f);
            debugDraw.Sphere(joints[3], .19f, mint);
        }

        void shapes()
        {
            if (showGrid)
                debugDraw.Grid(20, 1, {.14f, .20f, .29f}, {0, 0, 0});
            if (showPrimitives)
            {
                const vec3 coral{1, .44f, .38f}, purple{.74f, .53f, 1};
                debugDraw.Capsule({-4.25f, .48f, .8f}, {-3.95f, 1.96f, .8f}, .47f, coral);
                debugDraw.Sphere({-1.6f, .63f, 2.1f}, .62f, purple);
                debugDraw.Cube({2.1f, .48f, 3.55f}, .94f, Color::Cyan);
                debugDraw.Rectangle({2.1f, .02f, 3.55f}, {.72f, 0, 0}, {0, 0, .72f}, purple);
                debugDraw.Circle({-1.6f, .02f, 2.1f}, {0, 1, 0}, .8f, purple);
            }
            if (showFrustum)
            {
                const vec3 eye(-5.2f, 2.7f, -3.15f), target(-2, 1, -2.55f);
                const mat4 view = lookAtRH(eye, target, {0, 1, 0});
                debugDraw.Frustum(glm::perspectiveRH(radians(36.f), 1.45f, .28f, 2.25f) * view,
                                  {.38f, .62f, .98f});
                debugDraw.Arrow(eye, eye + normalize(target - eye) * 1.25f, Color::Blue);
            }
            if (showLights)
            {
                const vec3 sun{1, .76f, .28f};
                debugDraw.PointLight({-.45f, 3.3f, .3f}, .34f, sun);
                debugDraw.SpotLight({2.05f, 3.1f, -2.5f}, {-.12f, -1, .16f}, 2.75f, radians(14.f), sun);
            }
            if (showSkeleton)
                pose();
        }

        Result<> drawSample() override
        {
            const mat4 view = camera.CalculateViewMatrix();
            const float aspect = float(width()) / height();
            const mat4 model = world({0, 1.1f, 0}, {2.15f, 2.f, 1.55f}, time * .42f);
            // The GLM Camera sample shader remaps OpenGL clip depth. DebugDraw accepts Vulkan depth directly.
            solid.params.viewProjection = perspectiveNO(radians(42.f), aspect, .1f, 100.f) * view;
            solid.params.model = model;
            start();
            use(solid);
            EX_TRY(vertices(36));

            debugDraw.SetDepth(overlay ? DebugDraw::Depth::Overlay : DebugDraw::Depth::Tested);
            shapes();
            boundsAndBasis(model);
            testedCount = debugDraw.Vertices(DebugDraw::Depth::Tested).size() / 2;
            overlayCount = debugDraw.Vertices(DebugDraw::Depth::Overlay).size() / 2;
            EX_TRY(drawDebug(debugDraw, glm::perspectiveRH(radians(42.f), aspect, .1f, 100.f) * view));
            end();
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
