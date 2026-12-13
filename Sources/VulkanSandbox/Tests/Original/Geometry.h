#pragma once

#include "../Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial::Original
{
    struct Vertex
    {
        vec3 position;
        vec2 uv{};
    };

    struct Geometry
    {
        std::vector<Vertex> vertices;
        std::vector<uint32_t> indices;
    };

    inline Geometry pyramid()
    {
        return {{{{-1, -1, 0}, {0, 0}}, {{0, -1, 1}, {.5f, 0}}, {{1, -1, 0}, {1, 0}}, {{0, 1, 0}, {.5f, 1}}},
                {0, 3, 1, 1, 3, 2, 2, 3, 0, 0, 1, 2}};
    }

    inline Geometry cubeGeometry()
    {
        Geometry result;
        for (const auto& v : box())
        {
            result.indices.push_back(uint32_t(result.vertices.size()));
            result.vertices.push_back({vec3(v.position) * 2.f, vec2(v.uv)});
        }
        return result;
    }

    inline Geometry rectangle(float halfWidth, float halfHeight)
    {
        return {{{{-halfWidth, -halfHeight, 0}, {0, 0}},
                 {{halfWidth, -halfHeight, 0}, {1, 0}},
                 {{-halfWidth, halfHeight, 0}, {0, 1}},
                 {{halfWidth, halfHeight, 0}, {1, 1}}},
                {0, 1, 2, 1, 2, 3}};
    }

    struct IndexedMesh
    {
        Mesh mesh;
        uint32_t count{};

        Result<> init(Result<Buffer*> vertexData, Result<Buffer*> indexData, bool textured = false)
        {
            if (!vertexData)
                return std::unexpected(vertexData.error());
            if (!indexData)
                return std::unexpected(indexData.error());
            EX_TRY(mesh.vertices(0, *vertexData, sizeof(Vertex)));
            mesh.attribute(0, 3, offsetof(Vertex, position));
            if (textured)
                mesh.attribute(1, 2, offsetof(Vertex, uv));
            mesh.indices = *indexData;
            count = uint32_t(mesh.indices->size() / sizeof(uint32_t));
            return {};
        }
    };

    // The original transform and material blocks share one per-draw allocation.
    // The camera stays in its own per-frame buffer at binding 14.
    struct alignas(16) ObjectData
    {
        mat4 model{1};
        vec4 albedo{1};
    };
    static_assert(offsetof(ObjectData, albedo) == 64);

    struct CameraData
    {
        mat4 view{1}, projection{1};
    };

    inline Program solid()
    {
        return {"simple_pos_transform_ubo.vert", "simple_pos_transform_ubo.frag"};
    }

    inline Program textured()
    {
        return {"texture_shader_ubo.vert", "texture_shader_ubo.frag"};
    }

    struct FlyCamera
    {
        Camera camera;
        Buffer* buffer{};

        explicit FlyCamera(vec3 eye = {}, float pitch = 0) : camera(eye, {0, 1, 0}, -90, pitch, 2, .1f) {}

        Result<> apply(Inputs& inputs, Scene& scene, VkExtent2D extent)
        {
            CameraData matrices{
                camera.CalculateViewMatrix(),
                glm::perspectiveRH(radians(45.f), float(extent.width) / extent.height, .1f, 100.f)};
            scene.eye = vec4(camera.getCameraPosition(), 1);
            scene.inverseVP = inverse(matrices.projection * matrices.view);
            inputs.camera = buffer;
            return buffer->write(&matrices, sizeof(matrices));
        }
    };

    struct SkyFaces
    {
        uint32_t side{};
        std::vector<uint8_t> bytes;

        Result<> load(const std::array<fs::path, 6>& paths)
        {
            for (const auto& path : paths)
            {
                ImageData image;
                EX_ASSIGN(image, loadRgba(path));
                if (image.extent.width != image.extent.height || (side && side != image.extent.width))
                    return fail(ErrorKind::Asset, "Invalid cubemap face: " + path.string());
                side = image.extent.width;
                bytes.insert(bytes.end(), image.pixels.get(), image.pixels.get() + image.size());
            }
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Original
