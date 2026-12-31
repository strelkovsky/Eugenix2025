#pragma once

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <process.h>
#include <vector>
#include "Result.h"
#include "GpuLifetime.h"
#include "PipelineCatalog.h"
#include "Environment.h"
#include "Render/CacheDigest.h"

namespace Eugenix::Vulkan
{
    // Lifetime counters, independent of frame queries and command binding statistics.
    struct PipelineMetrics
    {
        uint32_t count{}, valid{}, hits{};
        double cpuMs{}, driverMs{};

        PipelineMetrics operator-(const PipelineMetrics& before) const
        {
            return {count - before.count, valid - before.valid, hits - before.hits,
                    cpuMs - before.cpuMs, driverMs - before.driverMs};
        }

        void print(const char* label, const char* type) const
        {
            std::printf("Pipeline %s %s | %u creates | %u valid | %u hits | CPU %.3f ms | driver %.3f ms\n",
                        label, type, count, valid, hits, cpuMs, driverMs);
        }
    };

    struct PipelineStats
    {
        PipelineMetrics graphics, compute;

        void print(const char* label) const
        {
            graphics.print(label, "graphics");
            compute.print(label, "compute");
        }
    };

    // Owned by one logical device. All creation calls and snapshots run on the render thread.
    class PipelineCache
    {
        using Clock = std::chrono::steady_clock;
        using Path = std::filesystem::path;

      public:
        PipelineCache() = default;
        PipelineCache(const PipelineCache&) = delete;
        PipelineCache& operator=(const PipelineCache&) = delete;

        VkPipelineCache handle() const { return _cache; }
        const PipelineStats& stats() const { return _stats; }
        const char* mode() const { return !_cache ? "off" : _path.empty() ? "memory" : "disk"; }
        bool feedback() const { return _feedback; }
        size_t loadedBytes() const { return _loaded; }
        double initMs() const { return _initMs; }

        Status init(VkDevice device, const VkPhysicalDeviceProperties& gpu, bool feedback,
                      const VkAllocationCallbacks* allocator)
        {
            _device = device;
            _allocator = allocator;
            _feedback = feedback;
            const auto start = Clock::now();
            const auto setting = environmentVariable(L"EUGENIX_VK_PIPELINE_CACHE");
            if (!setting.empty() && setting != L"off" && setting != L"disk" && setting != L"memory")
                return fail(ErrorKind::Initialization, "EUGENIX_VK_PIPELINE_CACHE must be off, memory or disk");

            if (setting != L"off")
            {
                std::vector<uint8_t> data;
                if (setting != L"memory")
                {
                    _path = cachePath(gpu);
                    if (!_path.empty())
                        data = load(gpu);
                }

                VkPipelineCacheCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
                info.initialDataSize = data.size();
                info.pInitialData = data.empty() ? nullptr : data.data();
                auto result = vkCreatePipelineCache(device, &info, allocator, &_cache);
                if (result != VK_SUCCESS && result != VK_ERROR_DEVICE_LOST && !data.empty())
                {
                    std::printf("Pipeline cache rejected by driver (%d), retrying empty\n", int(result));
                    data.clear();
                    info.initialDataSize = 0;
                    info.pInitialData = nullptr;
                    result = vkCreatePipelineCache(device, &info, allocator, &_cache);
                }
                if (result != VK_SUCCESS)
                {
                    _cache = VK_NULL_HANDLE;
                    if (result == VK_ERROR_DEVICE_LOST)
                        return checkResult(result, "vkCreatePipelineCache");
                    std::printf("Pipeline cache unavailable (%d)\n", int(result));
                }
                _loaded = data.size();
            }
            _initMs = elapsed(start);
            std::printf("Pipeline cache %s | feedback %s | loaded %zu bytes | init %.3f ms\n",
                        mode(), _feedback ? "on" : "off", _loaded, _initMs);
            return {};
        }

        void destroy(bool save)
        {
            if (_device)
                _stats.print("total");
            if (!_cache)
                return;

            if (save && !_path.empty() && (_stats.graphics.count || _stats.compute.count))
            {
                const auto start = Clock::now();
                bool unchanged{};
                const size_t bytes = store(unchanged);
                if (bytes)
                    std::printf("Pipeline cache %s %zu bytes | shutdown %.3f ms\n",
                                unchanged ? "unchanged" : "saved", bytes, elapsed(start));
                else
                    std::printf("Pipeline cache save failed or exceeded size limit\n");
            }
            vkDestroyPipelineCache(_device, _cache, _allocator);
            _cache = VK_NULL_HANDLE;
        }

        Pipelines::Catalog catalog;

        void release(VkPipeline pipeline, GpuLifetime* lifetime = nullptr)
        {
            if (!pipeline)
                return;
            catalog.retired(pipeline);
            auto destroy = [device = _device, allocator = _allocator, pipeline]() noexcept
            {
                vkDestroyPipeline(device, pipeline, allocator);
            };
            if (lifetime)
                lifetime->defer(destroy);
            else
                destroy();
        }

        Result<VkPipeline> create(VkGraphicsPipelineCreateInfo info, std::span<const std::string> names,
                                  const Pipelines::Layout* extra = nullptr)
        {
            return createPipeline(info, _stats.graphics, vkCreateGraphicsPipelines,
                                  "vkCreateGraphicsPipelines", names, extra);
        }

        Result<VkPipeline> create(VkComputePipelineCreateInfo info, std::span<const std::string> names,
                                  const Pipelines::Layout* extra = nullptr)
        {
            return createPipeline(info, _stats.compute, vkCreateComputePipelines,
                                  "vkCreateComputePipelines", names, extra);
        }

      private:
        static double elapsed(Clock::time_point start)
        {
            return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        }

        template<class Info, class Create>
        Result<VkPipeline> createPipeline(Info& info, PipelineMetrics& metrics, Create create, const char* name,
                                          std::span<const std::string> names, const Pipelines::Layout* extra)
        {
            VkPipelineCreationFeedback feedback{};
            VkPipelineCreationFeedbackCreateInfo query{VK_STRUCTURE_TYPE_PIPELINE_CREATION_FEEDBACK_CREATE_INFO};
            if (_feedback)
            {
                // Prepend to the local copy. Preserve rendering formats and descriptor heap flags.
                query.pNext = info.pNext;
                query.pPipelineCreationFeedback = &feedback;
                info.pNext = &query;
            }

            VkPipeline pipeline{};
            const auto start = Clock::now();
            const auto status = create(_device, _cache, 1, &info, _allocator, &pipeline);
            const double ms = elapsed(start);
            EX_TRY(checkResult(status, name));

            ++metrics.count;
            metrics.cpuMs += ms;
            if (feedback.flags & VK_PIPELINE_CREATION_FEEDBACK_VALID_BIT)
            {
                ++metrics.valid;
                metrics.driverMs += double(feedback.duration) * 1e-6;
                if (feedback.flags & VK_PIPELINE_CREATION_FEEDBACK_APPLICATION_PIPELINE_CACHE_HIT_BIT)
                    ++metrics.hits;
            }
            catalog.created(pipeline, info, names, extra, ms, feedback);
            return pipeline;
        }

        static Path cachePath(const VkPhysicalDeviceProperties& gpu)
        {
            Path dir = environmentVariable(L"EUGENIX_VK_PIPELINE_CACHE_DIR");
            if (dir.empty())
            {
                dir = environmentVariable(L"LOCALAPPDATA");
                if (dir.empty())
                    return {};
                dir /= L"Eugenix/VulkanSandbox/Pipelines";
            }
            std::error_code ec;
            std::filesystem::create_directories(dir, ec);
            if (ec)
            {
                std::printf("Pipeline cache directory unavailable (%d), using memory\n", ec.value());
                return {};
            }

            std::string uuid;
            for (auto byte : gpu.pipelineCacheUUID)
                uuid += std::format("{:02x}", byte);
            return dir / std::format("v1-{:x}-{:x}-{:x}-{}-{}.vkcache", gpu.vendorID, gpu.deviceID,
                                     gpu.driverVersion, sizeof(void*), uuid);
        }

        // A trailing checksum detects truncation and accidental damage before passing opaque
        // driver data back to Vulkan. Only load files from the user's trusted cache directory.
        std::vector<uint8_t> load(const VkPhysicalDeviceProperties& gpu)
        {
            std::ifstream file(_path, std::ios::binary | std::ios::ate);
            if (!file)
                return {};

            VkPipelineCacheHeaderVersionOne header{};
            uint64_t expected{};
            const auto size = static_cast<size_t>(file.tellg());
            if (size >= sizeof(header) + sizeof(expected) && size <= maxBytes + sizeof(expected))
            {
                std::vector<uint8_t> data(size - sizeof(expected));
                file.seekg(0);
                file.read(reinterpret_cast<char*>(data.data()), data.size());
                file.read(reinterpret_cast<char*>(&expected), sizeof(expected));
                std::memcpy(&header, data.data(), sizeof(header));
                if (file && header.headerSize == sizeof(header) &&
                    header.headerVersion == VK_PIPELINE_CACHE_HEADER_VERSION_ONE &&
                    header.vendorID == gpu.vendorID && header.deviceID == gpu.deviceID &&
                    std::memcmp(header.pipelineCacheUUID, gpu.pipelineCacheUUID, VK_UUID_SIZE) == 0 &&
                    cacheDigest(data.data(), data.size()) == expected)
                {
                    _loadedDigest = expected;
                    return data;
                }
            }
            std::printf("Pipeline cache ignored invalid file\n");
            return {};
        }

        size_t store(bool& unchanged) const
        {
            size_t size{};
            if (vkGetPipelineCacheData(_device, _cache, &size, nullptr) != VK_SUCCESS ||
                size < sizeof(VkPipelineCacheHeaderVersionOne) || size > maxBytes)
                return 0;
            std::vector<uint8_t> data(size);
            if (vkGetPipelineCacheData(_device, _cache, &size, data.data()) != VK_SUCCESS ||
                size < sizeof(VkPipelineCacheHeaderVersionOne))
                return 0;
            data.resize(size);
            const uint64_t hash = cacheDigest(data.data(), data.size());
            unchanged = size == _loaded && hash == _loadedDigest;
            if (unchanged)
                return size;

            // Never replace a good cache with a partial write. Each process owns its temporary file.
            Path temp = _path;
            temp += std::format(".{}.tmp", _getpid());
            std::ofstream file(temp, std::ios::binary | std::ios::trunc);
            if (!file)
                return 0;
            file.write(reinterpret_cast<const char*>(data.data()), data.size());
            file.write(reinterpret_cast<const char*>(&hash), sizeof(hash));
            file.close();
            std::error_code ec;
            if (file)
            {
                std::filesystem::rename(temp, _path, ec);
                if (!ec)
                    return size;
            }
            std::filesystem::remove(temp, ec);
            return 0;
        }

        static constexpr size_t maxBytes = 128u << 20;
        VkDevice _device{};
        VkPipelineCache _cache{};
        const VkAllocationCallbacks* _allocator{};
        bool _feedback{};
        Path _path;
        size_t _loaded{};
        uint64_t _loadedDigest{};
        double _initMs{};
        PipelineStats _stats;
    };
} // namespace Eugenix::Vulkan
