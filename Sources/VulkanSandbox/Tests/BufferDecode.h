#pragma once

#include <cstring>
#include <functional>
#include <optional>
#include <glm/glm.hpp>
#include <glm/packing.hpp>
#include "DrawTrace.h"

namespace Eugenix::Vulkan::BufferView
{
    using Bytes = std::span<const unsigned char>;
    using Kind = DrawTrace::Kind;
    using Role = DrawTrace::Role;
    using Command = DrawTrace::Command;
    using PositionDecoder = std::function<glm::vec3(glm::uvec4)>;

    // Vulkan offsets are byte offsets. The source may be unaligned, including uint16 indices.
    template<class T>
    bool read(Bytes bytes, size_t offset, T& result)
    {
        static_assert(std::is_trivially_copyable_v<T>);
        if (offset > bytes.size() || sizeof(T) > bytes.size() - offset)
            return false;
        std::memcpy(&result, bytes.data() + offset, sizeof(T));
        return true;
    }

    inline size_t records(Bytes bytes, size_t offset, size_t stride, size_t width)
    {
        if (!width || !stride || offset > bytes.size() || width > bytes.size() - offset)
            return 0;
        return 1 + (bytes.size() - offset - width) / stride;
    }

    struct Stream
    {
        std::string name;
        Role role{};
        uint32_t slot{};
        size_t start{}, length{};
        Bytes bytes;
        PositionDecoder position;
    };

    struct Value
    {
        glm::dvec4 data{};
        int components{};
        bool integer{};
    };

    inline Value decode(Bytes bytes, size_t offset, VkFormat format)
    {
        Value value;
        int n{};
        switch (format)
        {
            case VK_FORMAT_R32_SFLOAT: n = 1; break;
            case VK_FORMAT_R32G32_SFLOAT: n = 2; break;
            case VK_FORMAT_R32G32B32_SFLOAT: n = 3; break;
            case VK_FORMAT_R32G32B32A32_SFLOAT: n = 4; break;
            case VK_FORMAT_R32G32B32A32_UINT:
            {
                glm::uvec4 packed;
                if (read(bytes, offset, packed))
                    return {glm::dvec4(packed), 4, true};
                return {};
            }
            case VK_FORMAT_R32_UINT:
            {
                uint32_t word;
                if (read(bytes, offset, word))
                    return {{double(word), 0., 0., 0.}, 1, true};
                return {};
            }
            case VK_FORMAT_R16_UINT:
            {
                uint16_t word;
                if (read(bytes, offset, word))
                    return {{double(word), 0., 0., 0.}, 1, true};
                return {};
            }
            case VK_FORMAT_R16G16_SFLOAT:
            case VK_FORMAT_R8G8B8A8_UNORM:
            case VK_FORMAT_R8G8B8A8_SNORM:
            {
                uint32_t word;
                if (!read(bytes, offset, word))
                    return {};
                if (format == VK_FORMAT_R16G16_SFLOAT)
                    return {glm::dvec4(glm::unpackHalf2x16(word), 0., 0.), 2};
                return {glm::dvec4(format == VK_FORMAT_R8G8B8A8_UNORM ? glm::unpackUnorm4x8(word) :
                                                                          glm::unpackSnorm4x8(word)), 4};
            }
            default: return {};
        }
        float values[4]{};
        if (offset > bytes.size() || n * sizeof(float) > bytes.size() - offset)
            return {};
        std::memcpy(values, bytes.data() + offset, n * sizeof(float));
        value.components = n;
        for (int i = 0; i < n; ++i)
            value.data[i] = values[i];
        return value;
    }

    struct Mesh
    {
        std::vector<Stream> streams;
        std::vector<VkVertexInputAttributeDescription> attributes;
        std::vector<VkVertexInputBindingDescription> bindings;
        VkPrimitiveTopology topology{};
        VkIndexType indexType{};
        Command source{};

        Bytes data(Role role, uint32_t slot = 0) const
        {
            for (const auto& stream : streams)
                if (stream.role == role && stream.slot == slot)
                    return stream.bytes;
            return {};
        }

        size_t drawCount() const
        {
            if (!source.indirect())
                return 1;
            const size_t width = source.kind == Kind::Mesh ? sizeof(VkDrawMeshTasksIndirectCommandEXT) :
                                                              sizeof(VkDrawIndexedIndirectCommand);
            size_t count = std::min<size_t>(source.count, records(data(Role::Arguments), 0, source.stride, width));
            if (source.kind == Kind::Count)
            {
                uint32_t gpuCount{};
                if (!read(data(Role::Counter), 0, gpuCount))
                    return 0;
                count = std::min<size_t>(count, gpuCount);
            }
            return count;
        }

        std::optional<Command> draw(size_t i) const
        {
            if (i >= drawCount())
                return {};
            if (!source.indirect())
                return source;
            const auto bytes = data(Role::Arguments);
            const size_t offset = i * source.stride;
            if (source.kind == Kind::Mesh)
            {
                VkDrawMeshTasksIndirectCommandEXT mesh{};
                if (!read(bytes, offset, mesh))
                    return {};
                return Command{.kind = Kind::Mesh, .groups = {mesh.groupCountX, mesh.groupCountY, mesh.groupCountZ}};
            }
            VkDrawIndexedIndirectCommand args{};
            if (!read(bytes, offset, args))
                return {};
            return Command{Kind::Indexed, args.indexCount, args.instanceCount, args.firstIndex,
                           args.firstInstance, args.vertexOffset};
        }

        std::optional<uint32_t> index(size_t i) const
        {
            const auto bytes = data(Role::Index);
            if (indexType == VK_INDEX_TYPE_UINT16 && i < bytes.size() / 2)
            {
                uint16_t value{};
                read(bytes, 2 * i, value);
                return value;
            }
            if (indexType == VK_INDEX_TYPE_UINT32 && i < bytes.size() / 4)
            {
                uint32_t value{};
                read(bytes, 4 * i, value);
                return value;
            }
            return {};
        }

        std::optional<uint32_t> vertex(const Command& draw, uint32_t i) const
        {
            if (i >= draw.count)
                return {};
            const uint64_t first = uint64_t(draw.first) + i;
            if (!draw.indexed())
                return first <= UINT32_MAX ? std::optional<uint32_t>(uint32_t(first)) : std::nullopt;
            const auto raw = index(first);
            if (!raw)
                return {};
            const int64_t result = int64_t(*raw) + draw.base;
            if (result < 0 || result > UINT32_MAX)
                return {};
            return uint32_t(result);
        }

        Value attribute(const VkVertexInputAttributeDescription& a, uint32_t vertex, uint64_t instance) const
        {
            for (const auto& b : bindings)
                if (b.binding == a.binding)
                {
                    const uint64_t item = b.inputRate == VK_VERTEX_INPUT_RATE_INSTANCE ? instance : vertex;
                    if (item > UINT32_MAX)
                        return {};
                    return decode(data(Role::Vertex, b.binding), item * b.stride + a.offset, a.format);
                }
            return {};
        }

        std::optional<glm::vec3> position(const VkVertexInputAttributeDescription& a, uint32_t vertex) const
        {
            const auto v = attribute(a, vertex, 0);
            if (v.components < 2)
                return {};
            glm::vec3 xyz(v.data);
            if (a.format == VK_FORMAT_R32G32B32A32_UINT)
            {
                const auto it = std::ranges::find_if(streams, [&](const auto& s)
                    { return s.role == Role::Vertex && s.slot == a.binding; });
                if (it == streams.end() || !it->position)
                    return {};
                xyz = it->position(glm::uvec4(v.data));
            }
            for (int i = 0; i < 3; ++i)
                if (!std::isfinite(xyz[i]) || std::abs(xyz[i]) > 1e15f)
                    return {};
            return xyz;
        }
    };
} // namespace Eugenix::Vulkan::BufferView
