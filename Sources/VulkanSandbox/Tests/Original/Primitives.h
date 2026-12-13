#pragma once

#include "../Tutorials/RasterLesson.h"
#include "Geometry.h"

namespace Eugenix::Vulkan::Tutorial::Original
{
    class TriangleApp final : public RasterLesson
    {
      public:
        TriangleApp(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct ColoredVertex
        {
            vec3 position, rgb;
        };
        std::array<ColoredVertex, 3> points{
            {{{-1, -1, 0}, {1, 0, 0}}, {{0, 1, 0}, {0, 1, 0}}, {{1, -1, 0}, {0, 0, 1}}}};
        Mesh triangle;
        Buffer* stream{};
        Pass<vec4> program{{"simple_pos_color.vert", "simple_pos_color.frag"}};
        bool animate{};
        float speed = 1;

        Result<> prepareSample() override
        {
            encodedOutput = true;
            clearColor(0, 0, 0, 1);
            EX_ASSIGN(stream, frameStorage(sizeof(points)));
            EX_TRY(triangle.vertices(0, stream, sizeof(ColoredVertex)));
            triangle.attribute(0, 3, 0);
            triangle.attribute(1, 3, offsetof(ColoredVertex, rgb));
            return {};
        }

        void update(float dt) override
        {
            if (ImGui::IsKeyPressed(ImGuiKey_Tab, false))
                animate = !animate;
            if (animate)
            {
                auto& x = points[1].position.x;
                x += dt * speed;
                if (std::abs(x) >= 1)
                {
                    x = glm::clamp(x, -1.f, 1.f);
                    speed = -speed;
                }
            }
        }

        Result<> drawSample() override
        {
            EX_TRY(stream->write(points.data(), sizeof(points)));
            start(false);
            use(program);
            select(triangle);
            EX_TRY(vertices(3));
            end();
            return {};
        }
    };

    // Vulkan always consumes SPIR-V. The binary shader lesson also inspects the two modules.
    template <bool Inspect> class SquareApp final : public RasterLesson
    {
      public:
        SquareApp(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        IndexedMesh square;
        Pass<vec4> program{{"simple_pos.vert", "simple_pos.frag"}};
        std::array<uintmax_t, 2> sizes{};

        Result<> prepareSample() override
        {
            encodedOutput = true;
            clearColor(.2f, .3f, .3f, 1);
            const auto data = rectangle(.5f, .5f);
            EX_TRY(square.init(upload(data.vertices), upload(data.indices)));
            if constexpr (Inspect)
            {
                size_t i = 0;
                for (const auto& name : {program.program.vertex, program.program.fragment})
                {
                    std::error_code ec;
                    sizes[i++] = fs::file_size(fs::path(TUTORIAL_SPV) / (name + ".spv"), ec);
                    if (ec)
                        return fail(ErrorKind::Asset, name + ": " + ec.message());
                }
            }
            return {};
        }

        Result<> drawGui() override
        {
            if constexpr (Inspect)
            {
                ImGui::SetNextWindowPos({12, 12}, ImGuiCond_FirstUseEver);
                ImGui::Begin("SPIR-V modules", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
                ImGui::Text("simple_pos.vert.spv   %llu bytes", static_cast<unsigned long long>(sizes[0]));
                ImGui::Text("simple_pos.frag.spv   %llu bytes", static_cast<unsigned long long>(sizes[1]));
                ImGui::End();
            }
            return {};
        }

        Result<> drawSample() override
        {
            start(false);
            use(program);
            select(square.mesh);
            EX_TRY(indexed(square.count));
            end();
            return {};
        }
    };

    enum class SceneKind
    {
        Camera,
        Texture,
        Skybox,
        Sandbox,
        Uniforms
    };

    template <SceneKind Kind> class PrimitiveScene final : public RasterLesson
    {
      public:
        PrimitiveScene(const char* title, int frames) : RasterLesson(title, frames)
        {
            if constexpr (Kind == SceneKind::Sandbox)
                _config.vulkan.features.fillModeNonSolid = true;
        }

      private:
        static constexpr bool hasMaps = Kind == SceneKind::Texture || Kind == SceneKind::Sandbox;
        FlyCamera eye;
        IndexedMesh tetrahedron, block;
        Pass<ObjectData> program{hasMaps ? textured() : solid()};
        Texture *brick{}, *second{}, *sky{};

        Result<> prepareSample() override
        {
            encodedOutput = true;
            clearColor(.2f, 0, .2f, 1);
            EX_ASSIGN(eye.buffer, frameStorage(sizeof(CameraData)));
            const auto data = pyramid();
            EX_TRY(tetrahedron.init(upload(data.vertices), upload(data.indices), hasMaps));
            if constexpr (Kind == SceneKind::Camera || Kind == SceneKind::Uniforms)
            {
                const auto cubeData = cubeGeometry();
                EX_TRY(block.init(upload(cubeData.vertices), upload(cubeData.indices)));
            }
            if constexpr (hasMaps)
            {
                EX_ASSIGN(brick, loadMap("Textures/brick.png", false));
                if constexpr (Kind == SceneKind::Sandbox)
                    EX_ASSIGN(second, loadMap("Textures/dirt.png", false));
                else
                {
                    // TextureApp uses MakeEmptyImage(100, 100, 3) for its second texture.
                    std::vector<uint8_t> black(100 * 100 * 4);
                    for (size_t i = 3; i < black.size(); i += 4)
                        black[i] = 255;
                    EX_ASSIGN(second, pixels(100, 100, VK_FORMAT_R8G8B8A8_UNORM, black.data(), black.size()));
                }
                brick->repeat = second->repeat = true;
            }
            if constexpr (Kind == SceneKind::Skybox)
            {
                SkyFaces faces;
                EX_TRY(faces.load({"Textures/Skybox/right.jpg", "Textures/Skybox/left.jpg",
                                   "Textures/Skybox/top.jpg", "Textures/Skybox/bottom.jpg",
                                   "Textures/Skybox/front.jpg", "Textures/Skybox/back.jpg"}));
                EX_ASSIGN(sky, texture({faces.side, faces.side}, VK_FORMAT_R8G8B8A8_UNORM, 6));
                EX_TRY(queueUpload(sky, faces.bytes.data(), faces.bytes.size()));
            }
            return {};
        }

        void update(float dt) override
        {
            eye.camera.keyControl(getKeys(), dt);
            eye.camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if constexpr (Kind == SceneKind::Sandbox)
                if (ImGui::IsKeyPressed(ImGuiKey_Tab, false))
                    program.program.wire = !program.program.wire;
        }

        Result<> drawObject(const IndexedMesh& shape, float x, vec4 tint, Texture* map = nullptr)
        {
            const bool rotated = Kind == SceneKind::Camera && x > 0;
            program.params.model =
                world({x, 0, -3}, {.5f, .5f, rotated ? .5f : .75f}, rotated ? radians(45.f) : 0.f);
            program.params.albedo = tint;
            bindings.textures[0] = map;
            use(program);
            select(shape.mesh);
            return indexed(shape.count);
        }

        Result<> drawSample() override
        {
            EX_TRY(eye.apply(bindings, scene, extent));
            start();
            if constexpr (Kind == SceneKind::Skybox)
                EX_TRY(fullscreen("sky.frag", {.cube = sky}));
            if constexpr (Kind == SceneKind::Camera || Kind == SceneKind::Uniforms)
            {
                const bool colored = Kind == SceneKind::Uniforms;
                EX_TRY(drawObject(tetrahedron, -1, colored ? vec4(0, 1, 1, 1) : vec4(1)));
                EX_TRY(drawObject(block, 1, colored ? vec4(1, 1, 0, 1) : vec4(1)));
            }
            else
            {
                EX_TRY(drawObject(tetrahedron, -.6f, vec4(1), brick));
                EX_TRY(drawObject(tetrahedron, .6f, vec4(1), second));
            }
            if constexpr (!hasMaps)
                EX_TRY(drawObject(tetrahedron, 0, vec4(1)));
            end();
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Original
