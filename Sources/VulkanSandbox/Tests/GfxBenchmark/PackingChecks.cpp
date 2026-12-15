#include "Packing.h"

#include <array>
#include <cstdio>

namespace
{
    using namespace Eugenix::Vulkan::Tutorial::Bistro;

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
} // namespace

int main()
{
    const bool v = vertices(), r = references(), t = triangles();
    std::printf("Bistro packing checks | vertices %d | references %d | triangles %d\n", v, r, t);
    return v && r && t ? 0 : 1;
}
