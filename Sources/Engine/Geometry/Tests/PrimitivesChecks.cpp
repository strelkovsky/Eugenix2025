#include "Engine/Geometry/VertexFormats.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <limits>

namespace
{
    using namespace Eugenix::Geometry;
    using glm::vec3;
    int failures = 0;

    void check(bool valid, const char* message)
    {
        if (!valid)
        {
            std::fprintf(stderr, "%s\n", message);
            ++failures;
        }
    }

    bool near(float a, float b)
    {
        return std::abs(a - b) < 1.e-5f;
    }

    bool validMesh(const Result& result, size_t vertices, size_t triangles)
    {
        if (!result || result->vertices.size() != vertices || result->indices.size() != 3 * triangles)
            return false;
        const auto& mesh = *result;
        for (const auto& v : mesh.vertices)
        {
            if (!near(glm::length(v.normal), 1) || !near(glm::length(vec3(v.tangent)), 1) ||
                !near(glm::dot(v.normal, vec3(v.tangent)), 0) || std::abs(v.tangent.w) != 1 ||
                !(v.uv.x >= 0 && v.uv.x <= 1 && v.uv.y >= 0 && v.uv.y <= 1))
                return false;
        }
        std::vector<bool> used(vertices);
        for (auto index : mesh.indices)
        {
            if (index >= vertices)
                return false;
            used[index] = true;
        }
        for (size_t i = 0; i < mesh.indices.size(); i += 3)
        {
            const auto& a = mesh.vertices[mesh.indices[i]];
            const auto& b = mesh.vertices[mesh.indices[i + 1]];
            const auto& c = mesh.vertices[mesh.indices[i + 2]];
            const vec3 normal = glm::cross(b.position - a.position, c.position - a.position);
            const auto u = b.uv - a.uv, v = c.uv - a.uv;
            const float det = u.x * v.y - u.y * v.x;
            if (!(glm::dot(normal, a.normal + b.normal + c.normal) > 0 && det * a.tangent.w > 0))
                return false;
        }
        return std::all_of(used.begin(), used.end(), [](bool v) { return v; });
    }

    bool tutorialBox(const MeshData& mesh)
    {
        const vec3 normals[] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
        const vec3 tangents[] = {{0, 1, 0}, {0, 0, 1}, {1, 0, 0}};
        const glm::vec2 uv[] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
        const uint32_t indices[] = {0, 1, 2, 0, 2, 3};
        for (size_t face = 0; face < 6; ++face)
        {
            const auto n = normals[face], u = tangents[face / 2], v = glm::cross(n, u);
            const vec3 corners[] = {n - u - v, n + u - v, n + u + v, n - u + v};
            for (size_t i = 0; i < 4; ++i)
            {
                const auto& vertex = mesh.vertices[face * 4 + i];
                if (vertex.position != corners[i] || vertex.normal != n || vertex.uv != uv[i] ||
                    vertex.tangent != glm::vec4(u, 1))
                    return false;
            }
            for (size_t i = 0; i < 6; ++i)
                if (mesh.indices[face * 6 + i] != face * 4 + indices[i])
                    return false;
        }
        return true;
    }

    bool vertexStream(const MeshData& mesh, VertexFormat format, size_t count)
    {
        return WithVertices(
            mesh, format,
            [&](const auto& vertices, auto layout)
            {
                if (layout.size() != count || vertices.size() != mesh.vertices.size())
                    return false;
                for (size_t i = 0; i < vertices.size(); ++i)
                {
                    const auto& v = mesh.vertices[i];
                    const float* values[] = {&v.position.x, &v.normal.x, &v.uv.x, &v.tangent.x, &v.tangent.w};
                    const unsigned sizes[] = {3, 3, 2, 3, 1};
                    const auto* bytes = reinterpret_cast<const unsigned char*>(&vertices[i]);
                    size_t location = 0;
                    for (auto attribute : layout)
                    {
                        const size_t size = sizes[location] * sizeof(float);
                        if (attribute.components != sizes[location] ||
                            attribute.offset + size > sizeof(vertices[i]) ||
                            std::memcmp(bytes + attribute.offset, values[location], size) != 0)
                            return false;
                        ++location;
                    }
                }
                return true;
            });
    }

    bool roundSurface(const MeshData& mesh, float radius, float halfHeight, size_t segments)
    {
        for (const auto& v : mesh.vertices)
        {
            const vec3 center(0, glm::clamp(v.position.y, -halfHeight, halfHeight), 0);
            if (!near(glm::length(v.position - center - v.normal * radius), 0))
                return false;
        }
        for (size_t first = segments; first < mesh.vertices.size() - segments; first += segments + 1)
        {
            const auto& a = mesh.vertices[first];
            const auto& b = mesh.vertices[first + segments];
            if (a.position != b.position || a.normal != b.normal || a.tangent != b.tangent || a.uv.x != 0 ||
                b.uv.x != 1 || a.uv.y != b.uv.y)
                return false;
        }
        return near(mesh.vertices.front().position.y, halfHeight + radius) &&
               near(mesh.vertices.back().position.y, -halfHeight - radius);
    }

    void checkBounds()
    {
        check(!MeshData{}.Bounds(), "Empty mesh has no bounds");
        const auto point = ComputeBounds(std::array{vec3(-7, 3, 5)});
        check(point && point->box.center == vec3(-7, 3, 5) && point->box.extents == vec3(0) &&
                  point->sphere.radius == 0,
              "Single point");

        const auto flat = ComputeBounds(std::array{vec3(-4, 2, 0), vec3(-2, 4, 0), vec3(0, 2, 0)});
        check(flat && flat->box.center == vec3(-2, 3, 0) && flat->box.extents == vec3(2, 1, 0) &&
                  flat->sphere.center == flat->box.center && near(flat->sphere.radius, std::sqrt(5.f)),
              "Off-center planar mesh");
        if (point && flat)
        {
            const auto joined = MergeBounds(*point, *flat);
            check(joined && joined->box.center == vec3(-3.5f, 3, 2.5f) &&
                      joined->box.extents == vec3(3.5f, 1, 2.5f) &&
                      joined->sphere.radius >= glm::length(joined->box.extents),
                  "Combined bounds enclose both mesh parts");
        }

        const std::array skewed{vec3(-3, 0, 0), vec3(-2, 0, 0), vec3(5, 0, 0)};
        const auto centroid = ComputeCentroidSphere(skewed);
        check(centroid && centroid->center == vec3(0) && centroid->radius == 5.f,
              "LOD sphere must use the vertex mean instead of the box midpoint");
        const auto single = ComputeCentroidSphere(std::array{vec3(-7, 3, 5)});
        check(single && single->center == vec3(-7, 3, 5) && single->radius == 0.f,
              "Single vertex LOD sphere");
        check(!ComputeCentroidSphere(std::array<vec3, 0>{}) &&
                  !ComputeCentroidSphere(std::array{vec3(0), vec3(std::numeric_limits<float>::infinity())}),
              "Invalid LOD sphere accepted");

        const auto generated = CreateSphere(48, 32, 1);
        const auto sphere = generated ? generated->Bounds() : std::nullopt;
        check(sphere && near(sphere->sphere.radius, 1), "Sphere follows the vertices, not box corners");

        const auto next = std::nextafter(1.f, 2.f);
        const auto rounded = ComputeCentroidSphere(std::array{vec3(1), vec3(next)});
        check(rounded && double(rounded->radius) >= glm::length(glm::dvec3(next) - glm::dvec3(rounded->center)),
              "Centroid rounding excluded a vertex");
        const auto narrow = ComputeBounds(std::array{vec3(1), vec3(next)});
        check(narrow && narrow->box.extents.x >= next - 1.f && narrow->sphere.radius > 0,
              "Rounded center still encloses adjacent floats");
        const float max = std::numeric_limits<float>::max();
        const auto large = ComputeBounds(std::array{vec3(max, 0, 0), vec3(-max, 0, 0)});
        check(large && large->sphere.radius == max, "Avoid overflowing intermediate distances");
        check(!ComputeBounds(std::array{vec3(-max), vec3(max)}) &&
                  !ComputeBounds(std::array{vec3(0), vec3(std::numeric_limits<float>::infinity())}) &&
                  !ComputeBounds(std::array{vec3(std::numeric_limits<float>::quiet_NaN())}),
              "No partial or unrepresentable bounds");
    }
} // namespace

int main()
{
    checkBounds();
    const auto plane = CreatePlane(6, 4, 3, 2);
    check(validMesh(plane, 12, 12) && plane->vertices.front().position == vec3(-3, 0, 2) &&
              plane->vertices.back().position == vec3(3, 0, -2),
          "XZ grid dimensions and winding");
    check(validMesh(CreateBox(2, 3, 4), 24, 12), "Box face normals and UVs");
    const auto box = CreateBox(2, 2, 2);
    check(validMesh(box, 24, 12) && tutorialBox(*box), "Tutorial box face order, UVs and diagonals");
    check(box && vertexStream(*box, VertexFormat::Position, 1) &&
              vertexStream(*box, VertexFormat::PositionNormal, 2) &&
              vertexStream(*box, VertexFormat::Textured, 3) &&
              vertexStream(*box, VertexFormat::TangentSpace, 5),
          "Vertex streams and attribute offsets");
    const auto quad = CreateQuad(4, 4);
    check(validMesh(quad, 4, 2) && quad->vertices[0].position == vec3(-2, -2, 0) &&
              quad->vertices[2].position == vec3(2, 2, 0) && quad->vertices[0].uv == glm::vec2(0) &&
              quad->vertices[2].uv == glm::vec2(1) && quad->vertices[0].normal == vec3(0, 0, 1) &&
              quad->vertices[0].tangent == glm::vec4(1, 0, 0, 1) &&
              quad->indices == std::vector<uint32_t>{0, 1, 2, 0, 2, 3},
          "Normal mapping quad, tangent basis and UVs");
    check(validMesh(CreatePyramid(), 16, 6), "Pyramid base and sides");
    const auto sprite = CreateSprite({-2, -1}, {3, 5});
    check(validMesh(sprite, 4, 2) && sprite->vertices[2].position == vec3(-2, 5, 0) &&
              sprite->vertices[2].uv == glm::vec2(0),
          "Sprite top-left UV");

    check(sprite && vertexStream(*sprite, VertexFormat::TangentSpace, 5), "Negative tangent sign");
    check(validMesh(CreateSphere(3, 2), 10, 6), "Minimum sphere");
    const auto sphere = CreateSphere(13, 7, 2.5f);
    check(validMesh(sphere, 26 + 6 * 14, 2 * 13 * 6) && roundSurface(*sphere, 2.5f, 0, 13),
          "Sphere radius and UV seam");
    const auto capsule = CreateCapsule(12, 3, .75f, 3);
    check(validMesh(capsule, 24 + 6 * 13, 2 * 12 * 6) && roundSurface(*capsule, .75f, 1.5f, 12),
          "Capsule radius and cylinder join");
    const auto collapsed = CreateCapsule(12, 3, 1, 0);
    const auto reference = CreateSphere(12, 6, 1);
    check(validMesh(collapsed, 24 + 5 * 13, 2 * 12 * 5) && reference &&
              collapsed->indices == reference->indices && roundSurface(*collapsed, 1, 0, 12),
          "Zero cylinder must produce a sphere");

    check(!CreatePlane(1, 1, 0, 2) && !CreateBox(-1, 1, 1) && !CreateSprite({2, 1}, {1, 1}) &&
              !CreateQuad(0, 2) && !CreateQuad(1, -1) && !CreatePyramid(1, 0) && !CreateSphere(1, 1, 1) &&
              !CreateSphere(32, 16, 0) && !CreateCapsule(12, 0) && !CreateCapsule(8, 2, 1, -1),
          "Invalid dimensions");
    check(!CreateSphere(32, 16, std::numeric_limits<float>::quiet_NaN()) &&
              !CreateCapsule(8, 2, 1, std::numeric_limits<float>::infinity()),
          "Non-finite input");
    check(!CreatePlane(1, 1, UINT32_MAX, UINT32_MAX) && !CreateSphere(UINT32_MAX, UINT32_MAX) &&
              !CreateCapsule(8, UINT32_MAX),
          "Reject oversized meshes before allocation");
    return failures ? 1 : 0;
}
