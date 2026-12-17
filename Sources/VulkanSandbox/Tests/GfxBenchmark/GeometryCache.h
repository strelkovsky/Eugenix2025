#pragma once

#include "CookedScene.h"
#include <assimp/version.h>
#include <chrono>
#include <cstring>
#include <fstream>

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    namespace Cache
    {
        // Local, little-endian cache. Bump the version after any change to the cooking
        // algorithm, stored layouts, meshlet limits or packing conventions.
        struct Header
        {
            uint32_t magic{0x4f525442}, version{5}, meshoptimizer{MESHOPTIMIZER_VERSION};
            uint32_t assimp{aiGetVersionMajor() * 10000 + aiGetVersionMinor() * 100 + aiGetVersionPatch()};
            uint64_t options{}, source{}, checksum{};
        };

        // Word-wise checksum for detecting stale inputs and accidental file corruption.
        inline uint64_t digest(const void* data, size_t bytes, uint64_t hash = 14695981039346656037ull)
        {
            const auto* p = static_cast<const uint8_t*>(data);
            constexpr uint64_t prime = 1099511628211ull;
            while (bytes >= 8)
            {
                uint64_t word;
                std::memcpy(&word, p, sizeof(word));
                hash = (hash ^ word) * prime;
                p += 8;
                bytes -= 8;
            }
            for (size_t i = 0; i < bytes; ++i)
                hash = (hash ^ p[i]) * prime;
            return hash;
        }

        // This Bistro export stores all geometry in one external binary. Textures
        // have a separate cache and are resolved again on every run.
        inline bool fingerprint(const fs::path& directory, uint64_t& hash)
        {
            std::vector<char> buffer(1024 * 1024);
            for (const auto* name : {"bistro.gltf", "bistro.bin"})
            {
                std::ifstream input(directory / name, std::ios::binary);
                if (!input)
                    return false;
                uint64_t length = 0;
                while (input.read(buffer.data(), buffer.size()) || input.gcount())
                {
                    hash = digest(buffer.data(), size_t(input.gcount()), hash);
                    length += input.gcount();
                }
                if (!input.eof() || input.bad() || !length)
                    return false;
                hash = digest(&length, sizeof(length), hash);
            }
            return true;
        }

        enum class Codec
        {
            Raw,
            Vertex,
            Sequence
        };
        constexpr size_t limit = 512ull << 20;

        struct Writer
        {
            std::vector<uint8_t> data;
            bool append(const void* src, size_t bytes)
            {
                if (bytes > limit - data.size())
                    return false;
                const auto* p = static_cast<const uint8_t*>(src);
                data.insert(data.end(), p, p + bytes);
                return true;
            }

            template <class T> bool value(const T& v)
            {
                static_assert(std::is_trivially_copyable_v<T>);
                return append(&v, sizeof(v));
            }

            template <Codec codec = Codec::Raw, class T> bool array(const std::vector<T>& v)
            {
                static_assert(std::is_trivially_copyable_v<T>);
                if (v.size() > limit / sizeof(T) || !value(uint32_t(v.size())))
                    return false;
                if (v.empty())
                    return true;
                if constexpr (codec == Codec::Raw)
                    return append(v.data(), v.size() * sizeof(T));
                else
                {
                    std::vector<uint8_t> encoded;
                    size_t bytes;
                    if constexpr (codec == Codec::Vertex)
                    {
                        encoded.resize(meshopt_encodeVertexBufferBound(v.size(), sizeof(T)));
                        bytes = meshopt_encodeVertexBuffer(encoded.data(), encoded.size(), v.data(), v.size(),
                                                           sizeof(T));
                    }
                    else
                    {
                        // IndexBuffer may cyclically rotate triangles. Sequence preserves
                        // the exact order required by cluster hits and barycentric UVs.
                        encoded.resize(meshopt_encodeIndexSequenceBound(v.size(), UINT32_MAX));
                        bytes =
                            meshopt_encodeIndexSequence(encoded.data(), encoded.size(), v.data(), v.size());
                    }
                    return bytes && bytes <= limit && value(uint32_t(bytes)) && append(encoded.data(), bytes);
                }
            }

            bool string(const std::string& path)
            {
                return path.size() <= 4096 && value(uint32_t(path.size())) &&
                       append(path.data(), path.size());
            }
        };

        struct Reader
        {
            std::span<const uint8_t> data;
            size_t remaining = limit;

            template <class T> bool value(T& v)
            {
                static_assert(std::is_trivially_copyable_v<T>);
                if (data.size() < sizeof(v))
                    return false;
                std::memcpy(&v, data.data(), sizeof(v));
                data = data.subspan(sizeof(v));
                return true;
            }

            template <Codec codec = Codec::Raw, class T> bool array(std::vector<T>& v)
            {
                static_assert(std::is_trivially_copyable_v<T>);
                uint32_t count;
                if (!value(count) || count > remaining / sizeof(T))
                    return false;
                if (!count)
                    return true;
                remaining -= count * sizeof(T);
                uint32_t bytes = uint32_t(count * sizeof(T));
                if constexpr (codec != Codec::Raw)
                    if (!value(bytes) || !bytes)
                        return false;
                if (data.size() < bytes)
                    return false;
                const auto block = data.first(bytes);
                data = data.subspan(bytes);
                v.resize(count);
                if constexpr (codec == Codec::Vertex)
                    return meshopt_decodeVertexBuffer(v.data(), count, sizeof(T), block.data(), bytes) == 0;
                if constexpr (codec == Codec::Sequence)
                    return meshopt_decodeIndexSequence(v.data(), count, sizeof(T), block.data(), bytes) == 0;
                std::memcpy(v.data(), block.data(), bytes);
                return true;
            }

            bool string(std::string& path)
            {
                uint32_t bytes;
                if (!value(bytes) || bytes > 4096 || bytes > data.size())
                    return false;
                path.assign(reinterpret_cast<const char*>(data.data()), bytes);
                data = data.subspan(bytes);
                return true;
            }
        };

        // Keep the file order in one place. Never serialize a Material with its GPU pointers.
        template <class Archive> bool transfer(Archive& io, CookedScene& scene)
        {
            auto& m = scene.model;
            auto& mesh = scene.meshlets;
            auto& ray = scene.clusters;
            uint32_t materials = uint32_t(m.materials.size());
            if (!io.value(materials) || !materials || materials > 65536)
                return false;
            if constexpr (std::is_same_v<Archive, Reader>)
            {
                m.materials.resize(materials);
                m.sources.resize(materials);
            }
            for (size_t i = 0; i < materials; ++i)
            {
                auto& a = m.materials[i];
                auto& paths = m.sources[i];
                uint8_t flags = uint8_t(a.foliage) | (a.glass << 1) | (a.doubleSided << 2);
                if (!io.value(flags) || flags > 7 || !io.string(paths.albedo) || !io.string(paths.normal) ||
                    !io.string(paths.properties) || !io.string(paths.emission))
                    return false;
                if constexpr (std::is_same_v<Archive, Reader>)
                {
                    a.foliage = (flags & 1) != 0;
                    a.glass = (flags & 2) != 0;
                    a.doubleSided = (flags & 4) != 0;
                }
            }
            // Counters are present only when their respective preprocessing steps ran.
            if (m.filter != IndexFilter::Off && !io.value(m.filtering))
                return false;
            if (m.remap != VertexRemap::Off && !io.value(m.remapping))
                return false;
            return io.value(scene.triangles) && io.value(scene.positionStep) && io.value(scene.maxError) &&
                   io.value(m.stats) && io.array(m.groups) && io.array(m.primitives) &&
                   io.template array<Codec::Vertex>(m.vertices) &&
                   io.template array<Codec::Vertex>(scene.packed) &&
                   io.template array<Codec::Sequence>(m.indices) && io.value(mesh.batchCount) &&
                   io.value(mesh.coneCount) && io.value(mesh.singleSidedCones) && io.value(mesh.shortCount) &&
                   io.value(mesh.unpackedWords) && io.value(mesh.levels) && io.array(mesh.groups) &&
                   io.array(mesh.clusters) && io.array(mesh.words) && io.array(ray.ranges) &&
                   io.template array<Codec::Sequence>(ray.remap) && io.array(ray.indices);
        }

        inline bool valid(const CookedScene& scene, const CookOptions& options)
        {
            const auto& m = scene.model;
            const auto& mesh = scene.meshlets;
            const auto& ray = scene.clusters;
            const size_t vertices = options.packVertices ? scene.packed.size() : m.vertices.size();
            const auto& stats = m.remapping;
            if (options.remap != VertexRemap::Off &&
                (vertices + stats.duplicates + stats.unused != stats.input ||
                 stats.affected > m.primitives.size()))
                return false;
            if (!vertices || m.groups.empty() || m.primitives.empty() || !scene.triangles ||
                scene.triangles * 3ull > m.indices.size() || m.indices.size() % 3 ||
                mesh.groups.size() != mesh.batchCount + m.primitives.size() ||
                mesh.clusters.size() != size_t(mesh.levels[0]) + mesh.levels[1] + mesh.levels[2] ||
                (options.meshShader && mesh.words.empty()) ||
                (options.clusters &&
                 (ray.ranges.size() != mesh.levels[0] || ray.indices.size() != 3ull * scene.triangles)))
                return false;
            const auto validSphere = [](const Math::BoundingSphere& sphere)
            {
                return std::isfinite(sphere.radius) && sphere.radius >= 0.f &&
                       std::isfinite(sphere.center.x) && std::isfinite(sphere.center.y) &&
                       std::isfinite(sphere.center.z);
            };
            for (const auto& group : m.groups)
                if (!validSphere(group.sphere) || group.material >= m.materials.size() ||
                    m.sources[group.material].albedo.empty() || m.sources[group.material].normal.empty() ||
                    size_t(group.first) + group.count > m.indices.size() ||
                    size_t(group.primitiveStart) + group.primitiveCount > m.primitives.size())
                    return false;
            for (size_t i = 0; i < m.primitives.size(); ++i)
            {
                const auto& part = m.primitives[i];
                const auto& sphere = part.sphere;
                if (!validSphere(sphere) ||
                    mesh.groups[mesh.batchCount + i].sphere != vec4(sphere.center, sphere.radius))
                    return false;
                if (part.material >= m.materials.size() || size_t(part.first) + part.count > m.indices.size())
                    return false;
                for (const auto& lod : part.lods)
                    if (size_t(lod.first) + lod.count > m.indices.size())
                        return false;
            }
            for (size_t i = 0; i < mesh.batchCount; ++i)
            {
                const auto& range = mesh.groups[i].range;
                if (!range.y || range.y > MeshletData::batchSize ||
                    size_t(range.x) + range.y > mesh.clusters.size() || range.z >= m.groups.size())
                    return false;
            }
            uint32_t cones = 0;
            for (const auto& cluster : mesh.clusters)
            {
                if (cluster.parent < mesh.batchCount || cluster.parent >= mesh.groups.size() ||
                    cluster.level >= mesh.levels.size() || !validSphere({cluster.center, cluster.radius}) ||
                    !cluster.count || cluster.count % 3 || cluster.count > 3 * options.maxTriangles ||
                    size_t(cluster.first) + cluster.count > m.indices.size() ||
                    (options.meshShader && (cluster.dataOffset >= mesh.words.size() ||
                                            ((mesh.words[cluster.dataOffset] >> 8) & 255u) != cluster.count / 3)))
                    return false;
                if (options.meshShader)
                {
                    const auto header = mesh.words[cluster.dataOffset];
                    const bool present = (header & hasCone) != 0;
                    const auto flags = header & (hasCone | snormCone | sphereCone);
                    if (flags != (present ? options.cones.flags() : 0u) ||
                        (present && (!options.taskShader || cluster.dataOffset < options.cones.words())))
                        return false;
                    cones += present;
                }
            }
            if (cones != mesh.coneCount || mesh.singleSidedCones > cones)
                return false;
            size_t indexBase = 0, vertexBase = 0;
            for (const auto& range : ray.ranges)
            {
                if (range.group >= m.groups.size() || range.first != indexBase || !range.vertexCount ||
                    range.vertexCount > MeshletData::maxVertices || !range.triangleCount ||
                    range.triangleCount > options.maxTriangles)
                    return false;
                const size_t end = indexBase + 3 * range.triangleCount;
                if (end > ray.indices.size() || end > m.indices.size() ||
                    vertexBase + range.vertexCount > ray.remap.size())
                    return false;
                for (; indexBase < end; ++indexBase)
                {
                    const auto local = ray.indices[indexBase];
                    if (local >= range.vertexCount || ray.remap[vertexBase + local] != m.indices[indexBase])
                        return false;
                }
                vertexBase += range.vertexCount;
            }
            if (indexBase != ray.indices.size() || vertexBase != ray.remap.size())
                return false;
            for (auto index : m.indices)
                if (index >= vertices)
                    return false;
            for (auto index : ray.remap)
                if (index >= vertices)
                    return false;
            return true;
        }

        inline bool load(const fs::path& path, const Header& key, const CookOptions& options,
                         CookedScene& scene, uint64_t& bytes)
        {
            std::error_code ec;
            const auto size = fs::file_size(path, ec);
            if (ec || size <= sizeof(Header) || size - sizeof(Header) > limit)
                return false;
            std::ifstream file(path, std::ios::binary);
            Header h;
            if (!file.read(reinterpret_cast<char*>(&h), sizeof(h)) || h.magic != key.magic ||
                h.version != key.version || h.meshoptimizer != key.meshoptimizer || h.assimp != key.assimp ||
                h.options != key.options || h.source != key.source)
                return false;
            std::vector<uint8_t> payload(size_t(size - sizeof(h)));
            if (!file.read(reinterpret_cast<char*>(payload.data()), payload.size()) ||
                digest(payload.data(), payload.size()) != h.checksum)
                return false;
            Reader reader{payload};
            CookedScene decoded;
            decoded.model.optimization = options.optimization;
            decoded.model.filter = options.filter;
            decoded.model.remap = options.remap;
            decoded.model.lodGeneration = options.lodGeneration;
            decoded.model.lodWeights = options.lodProfile.weights;
            if (!transfer(reader, decoded) || !reader.data.empty() || !valid(decoded, options))
                return false;
            scene = std::move(decoded);
            bytes = size;
            return true;
        }

        inline bool store(const fs::path& path, Header h, CookedScene& scene, uint64_t& bytes)
        {
            std::error_code ec;
            fs::create_directories(path.parent_path(), ec);
            if (ec)
                return false;
            Writer writer;
            if (!transfer(writer, scene))
                return false;
            h.checksum = digest(writer.data.data(), writer.data.size());
            auto temp = path;
            temp +=
                "." + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".tmp";
            std::ofstream file(temp, std::ios::binary | std::ios::trunc);
            if (!file)
                return false;
            file.write(reinterpret_cast<const char*>(&h), sizeof(h));
            file.write(reinterpret_cast<const char*>(writer.data.data()), writer.data.size());
            file.close();
            if (file)
            {
                fs::rename(temp, path, ec);
                if (!ec)
                {
                    bytes = sizeof(h) + writer.data.size();
                    return true;
                }
            }
            fs::remove(temp, ec);
            return false;
        }
    } // namespace Cache

    struct GeometryCache
    {
        const char* status = "off";
        double elapsedMs{};
        uint64_t bytes{};

        Result<> prepare(const fs::path& directory, const CookOptions& options, CookedScene& scene)
        {
            using namespace std::chrono;
            const auto mode = environment("EUGENIX_BISTRO_GEOMETRY_CACHE");
            if (!mode.empty() && mode != "off" && mode != "on" && mode != "rebuild")
                return fail(ErrorKind::Initialization,
                            "EUGENIX_BISTRO_GEOMETRY_CACHE must be off, on or rebuild");
            const auto start = steady_clock::now();
            Cache::Header key;
            key.options = uint32_t(options.optimization) | (options.packVertices << 2) |
                          (options.packMeshlets << 3) | (options.meshShader << 4) |
                          (options.taskShader << 5) | (options.clusters << 6) |
                          (uint32_t(options.filter) << 7) | (uint32_t(options.lodError) << 9) |
                          (uint32_t(options.meshletOrder) << 10) | (uint32_t(options.meshletBuild) << 11) |
                          (uint32_t(options.remap) << 14) | (uint32_t(options.lodGeneration) << 16) |
                          (options.lodProfile.cacheKey << 17) | (options.cones.snorm << 19) |
                          (options.cones.sphere << 20);
            // Keep the original 64/124 keys. Bit 13 selects the 64/96 shader and topology.
            if (options.maxTriangles == MeshletBuilder::niagaraTriangles)
                key.options |= 1ull << 13;
            // Only hybrid topology depends on the RT error budget. Zero denotes fixed LOD0.
            if (options.meshletBuild == MeshletBuild::Hybrid && options.rayLod.adaptive)
                key.options |= uint64_t(std::bit_cast<uint32_t>(options.rayLod.budget)) << 32;
            const bool enabled = mode == "on" || mode == "rebuild";
            const bool available = enabled && Cache::fingerprint(directory, key.source);
            fs::path path;
            if (available)
            {
                const auto root = environment("EUGENIX_BISTRO_GEOMETRY_DIR");
                const auto folder =
                    root.empty()
                        ? (fs::path(SANDBOX_ASSETS) / "../../Build/BistroGeometry").lexically_normal()
                        : fs::path(root);
                path = folder / ("bistro-" + std::to_string(key.options) + ".cache");
            }
            if (available && mode == "on" && Cache::load(path, key, options, scene, bytes))
            {
                scene.selectRayLevels(options.rayLod);
                status = "hit";
            }
            else
            {
                EX_TRY(scene.cook(directory, options));
                if (available && Cache::store(path, key, scene, bytes))
                    status = mode == "rebuild" ? "rebuilt" : "miss";
                else if (enabled)
                    status = "bypass";
            }
            // CLAS can be rebuilt later from either a fresh import or a cache hit.
            scene.clusters.maxTriangles = options.maxTriangles;
            elapsedMs = duration<double, std::milli>(steady_clock::now() - start).count();
            std::printf("Bistro geometry cache %s | %.2f MiB | %.3f ms\n", status, double(bytes) / 1048576.,
                        elapsedMs);
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
