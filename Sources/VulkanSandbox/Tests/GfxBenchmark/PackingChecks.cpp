#include "Packing.h"

#include <array>
#include <cstdio>

namespace
{
    using namespace Eugenix::Vulkan::Tutorial::Bistro;

    static_assert(canPackTaskPayload(1u << 24, 256));
    static_assert(!canPackTaskPayload((1u << 24) + 1, 256));
    static_assert(!canPackTaskPayload(1u << 24, 257));

    bool vertices()
    {
        const VertexCodec codec({72.f, 0.f, 55.f});
        const glm::vec2 uv(-17.125f, 4.003f);
        for (const glm::vec3 p :
             {glm::vec3(-72, 0, 55), glm::vec3(72, 0, -55), glm::vec3(0), glm::vec3(-3.1234f, 0, 1.2345f)})
        {
            for (const glm::vec3 normal : {glm::vec3(0), glm::vec3(0, 0, -1), glm::vec3(1, 0, 0),
                                           glm::vec3(-1, 2, -3), glm::vec3(1, -3, 5)})
            {
                const auto v = codec.encode(p, normal, uv);
                const auto error = glm::abs(codec.position(v) - p);
                if (glm::any(glm::greaterThan(error, .51f * codec.step)) || error.y != 0.f)
                    return false;
                for (int i = 0; i < 2; ++i)
                {
                    const auto decoded = std::bit_cast<float>(v[i + 2] & ~1023u);
                    if (std::abs(decoded - uv[i]) > std::abs(uv[i]) / 16384.f)
                        return false;
                }
                if ((v.x >> 31) != uint32_t(normal == glm::vec3(0)))
                    return false;
                if (v.x >> 31)
                    continue;
                const auto xy = glm::vec2(v.z & 1023u, v.w & 1023u) * (2.f / 1023.f) - 1.f;
                const float z = 1.f - std::abs(xy.x) - std::abs(xy.y);
                const glm::vec3 n(z < 0.f ? VertexCodec::fold(xy) : xy, z);
                if (glm::dot(glm::normalize(normal), glm::normalize(n)) < .99998f)
                    return false;
            }
        }
        return true;
    }

    bool cones(bool sphere)
    {
        const ConeLayout fp32{.sphere = sphere};
        const ConeLayout snorm{.snorm = true, .sphere = sphere};
        const auto originWords = sphere ? 4u : 3u;
        const auto flags = hasCone | (sphere ? sphereCone : 0u);
        std::vector<uint32_t> words;
        meshopt_Bounds invalid{};
        invalid.cone_cutoff = 1.f;
        if (appendCone(words, invalid, snorm) || appendCone(words, invalid, fp32) || !words.empty())
            return false;

        // A tilted pair of faces, including negative axis components and non-zero apex coordinates.
        constexpr unsigned int indices[] = {0, 1, 2, 0, 2, 3};
        for (int i = -10; i <= 10; ++i)
        {
            const float vertices[][3] = {{1, 2, 3}, {2, 2, 3 + .2f * i}, {2, 3, 4}, {1, 3, 3}};
            const auto b = meshopt_computeClusterBounds(indices, 6, vertices[0], 4, sizeof(vertices[0]));
            words.clear();
            if (appendCone(words, b, fp32) != flags || words.size() != originWords + 4 ||
                appendCone(words, b, snorm) != (flags | snormCone) ||
                words.size() != fp32.words() + snorm.words() || words.size() != 2 * originWords + 5)
                return false;
            if (sphere && (std::bit_cast<float>(words[3]) != b.radius || words[3] != words[fp32.words() + 3]))
                return false;
            const auto packed = glm::unpackSnorm4x8(words.back());
            float margin = 0.f;
            for (int j = 0; j < 3; ++j)
            {
                if (words[j] != words[fp32.words() + j] ||
                    std::bit_cast<float>(words[j]) != (sphere ? b.center[j] : b.cone_apex[j]) ||
                    std::bit_cast<float>(words[originWords + j]) != b.cone_axis[j] ||
                    std::abs(packed[j] - b.cone_axis_s8[j] / 127.f) > 1e-6f)
                    return false;
                margin += std::abs(packed[j] - b.cone_axis[j]);
            }
            if (std::bit_cast<float>(words[originWords + 3]) != b.cone_cutoff ||
                std::abs(packed.w - b.cone_cutoff_s8 / 127.f) > 1e-6f ||
                (packed.w < 1.f && packed.w + 1e-6f < b.cone_cutoff + margin))
                return false;
        }
        return true;
    }

    bool sphereCulling(bool snorm)
    {
        constexpr unsigned int indices[] = {0, 1, 2};
        constexpr float vertices[][3] = {{0, 0, 0}, {2, 0, 0}, {0, 2, 0}};
        const auto bounds = meshopt_computeClusterBounds(indices, 3, vertices[0], 3, sizeof(vertices[0]));
        std::vector<uint32_t> words;
        const ConeLayout layout{.snorm = snorm, .sphere = true};
        if (appendCone(words, bounds, layout) != layout.flags() || words.size() != layout.words())
            return false;

        // Mirror the task shader on a +Z face. Keep the whole sphere, even on the back side.
        const auto value = [&](size_t i) { return std::bit_cast<float>(words[i]); };
        const glm::vec3 center(value(0), value(1), value(2));
        const float radius = value(3);
        const auto cone = snorm ? glm::unpackSnorm4x8(words[4]) : glm::vec4(value(4), value(5), value(6), value(7));
        const auto reject = [&](glm::vec3 eye)
        {
            const auto delta = center - eye;
            const auto distance = glm::length(delta);
            return distance > radius && glm::dot(delta, glm::vec3(cone)) > cone.w * distance + radius + 1e-5f;
        };
        const glm::vec3 step(0, 0, radius);
        return !reject(center) && !reject(center - .5f * step) && !reject(center - step) &&
               !reject(center + 2.f * step) && reject(center - 2.f * step);
    }

    bool references()
    {
        constexpr uint32_t low = 123456;
        for (uint32_t width : {65535u, 65536u})
        {
            const uint32_t ids[] = {7, 7 + width, 15, 25, 30};
            for (size_t count : {3, 4, 5})
            {
                std::vector<uint32_t> words;
                const bool small = appendReferences(words, std::span(ids).first(count), low, true);
                if (small != (width == 65535 && count >= 4) ||
                    words.size() != (small ? 1 + (count + 1) / 2 : count))
                    return false;
                for (size_t i = 0; i < count; ++i)
                {
                    const auto id =
                        small ? words[0] + ((words[1 + i / 2] >> (16 * (i % 2))) & 65535u) : words[i];
                    if (id != low + ids[i])
                        return false;
                }
            }
        }
        return true;
    }

    bool triangles()
    {
        std::array<unsigned char, 124 * 3> ids{};
        for (size_t i = 0; i < ids.size(); ++i)
            ids[i] = static_cast<unsigned char>((i * 13 + 7) % 64);

        for (size_t count = 1; count <= 124; ++count)
        {
            std::vector<uint32_t> words;
            appendTriangles(words, std::span(ids).first(3 * count), true);
            if (words.size() != (count * 3 + 3) / 4)
                return false;
            for (size_t i = 0; i < 3 * count; ++i)
                if (((words[i / 4] >> ((i % 4) * 8)) & 255u) != ids[i])
                    return false;
        }
        return true;
    }

    // Rotate corners cyclically to compare triangle multisets without losing winding or duplicates.
    using Face = std::array<uint32_t, 3>;

    Face oriented(uint32_t a, uint32_t b, uint32_t c)
    {
        return std::min({Face{a, b, c}, Face{b, c, a}, Face{c, a, b}});
    }

    bool payload(bool compact, bool wide)
    {
        constexpr uint32_t low = 19000;
        const std::array<uint32_t, 7> vertices{30, 2, 7, 26, 13, 9, wide ? 90000u : 41u};
        constexpr std::array<unsigned char, 21> faces{
            0, 1, 2, 4, 5, 6, 2, 1, 3, 5, 4, 3, 2, 3, 4, 0, 1, 2, 6, 1, 0};
        std::vector<Face> expected;
        for (size_t i = 0; i < faces.size(); i += 3)
            expected.push_back(oriented(low + vertices[faces[i]], low + vertices[faces[i + 1]],
                                        low + vertices[faces[i + 2]]));
        std::ranges::sort(expected);

        for (auto order : {MeshletOrder::Scan, MeshletOrder::Level1})
        {
            auto ids = vertices;
            auto indices = faces;
            std::vector<uint32_t> words;
            const bool narrow = appendMeshletPayload(words, ids, indices, low, compact, order);
            const size_t start = narrow ? 1 + (ids.size() + 1) / 2 : ids.size();
            const size_t stride = compact ? 4 : 3;
            if (narrow != (compact && !wide) || words.size() != start + (indices.size() + stride - 1) / stride)
                return false;
            const bool changed = ids != vertices || indices != faces;
            if (changed != (order == MeshletOrder::Level1))
                return false;

            std::array<uint32_t, faces.size()> decoded{};
            for (size_t i = 0; i < decoded.size(); ++i)
            {
                const auto local = (words[start + i / stride] >> (8 * (i % stride))) & 255u;
                if (local >= ids.size())
                    return false;
                decoded[i] = narrow ? words[0] + ((words[1 + local / 2] >> (16 * (local % 2))) & 65535u)
                                    : words[local];
            }
            std::vector<Face> actual;
            for (size_t i = 0; i < decoded.size(); i += 3)
                actual.push_back(oriented(decoded[i], decoded[i + 1], decoded[i + 2]));
            std::ranges::sort(actual);
            if (actual != expected)
                return false;
        }
        return true;
    }
} // namespace

int main()
{
    const bool v = vertices(), r = references(), t = triangles();
    const bool c = cones(false) && cones(true) && sphereCulling(false) && sphereCulling(true);
    const bool p = payload(false, false) && payload(true, false) && payload(true, true);
    std::printf("Bistro packing checks | vertices %d | references %d | triangles %d | payload %d | cones %d\n",
                v, r, t, p, c);
    return v && r && t && p && c ? 0 : 1;
}
