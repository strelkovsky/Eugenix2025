#pragma once

#include "Result.h"
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace Eugenix::Vulkan
{
    struct GpuTiming
    {
        std::optional<double> frameMs;
        // Scratch storage is valid until the next read. Consume it in onFrameComplete.
        std::span<const double> intervals;
    };

    // Default to the original pair of core Vulkan 1.0 timestamps per frame slot.
    // Opt-in checkpoints divide that same frame time into consecutive intervals.
    class GpuTimestamps
    {
      public:
        Result<> initialize(VkPhysicalDevice gpu, VkDevice device, uint32_t family, uint32_t frameCount,
                            uint32_t maxCheckpoints = 0)
        {
            uint32_t count{};
            vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, nullptr);
            std::vector<VkQueueFamilyProperties> families(count);
            vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, families.data());
            if (family >= count)
                return fail(ErrorKind::InvalidState, "Invalid graphics queue family");

            VkPhysicalDeviceProperties properties{};
            vkGetPhysicalDeviceProperties(gpu, &properties);
            _validBits = families[family].timestampValidBits;
            _period = properties.limits.timestampPeriod;
            if (!_validBits || _period <= 0)
                return {};

            VkQueryPoolCreateInfo info{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            info.queryType = VK_QUERY_TYPE_TIMESTAMP;
            _stride = maxCheckpoints + 2;
            _counts.resize(frameCount);
            _ticks.resize(_stride);
            _intervals.resize(_stride - 1);
            info.queryCount = _stride * frameCount;
            VkQueryPool pool{};
            EX_TRY(checkResult(vkCreateQueryPool(device, &info, nullptr, &pool), "vkCreateQueryPool"));
            _pool = pool;
            return {};
        }

        bool supported() const
        {
            return _pool != VK_NULL_HANDLE;
        }

        void begin(VkCommandBuffer cmd, uint32_t slot)
        {
            if (!_pool)
                return;
            _counts[slot] = 1;
            vkCmdResetQueryPool(cmd, _pool, _stride * slot, _stride);
            vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, _pool, _stride * slot);
        }

        // Reserve the last query for the end of the frame. Never read reset, unwritten queries.
        Result<> checkpoint(VkCommandBuffer cmd, uint32_t slot)
        {
            if (!_pool || _stride == 2)
                return {};
            if (_counts[slot] >= _stride - 1)
                return fail(ErrorKind::InvalidState, "GPU timestamp checkpoint capacity exceeded");
            end(cmd, slot);
            return {};
        }

        void end(VkCommandBuffer cmd, uint32_t slot)
        {
            if (_pool)
                vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, _pool,
                                    _stride * slot + _counts[slot]++);
        }

        // Unsigned subtraction also covers rollover when all 64 bits are valid.
        static constexpr double milliseconds(uint64_t start, uint64_t finish, uint32_t bits, double period)
        {
            const uint64_t mask = bits == 64 ? UINT64_MAX : (uint64_t{1} << bits) - 1;
            return double((finish - start) & mask) * period / 1'000'000.0;
        }

        static constexpr double split(std::span<const uint64_t> ticks, std::span<double> intervals,
                                      uint32_t bits, double period)
        {
            for (size_t i = 1; i < ticks.size(); ++i)
                intervals[i - 1] = milliseconds(ticks[i - 1], ticks[i], bits, period);
            return milliseconds(ticks.front(), ticks.back(), bits, period);
        }

        // The slot fence has already signaled. Never introduce a second wait on the CPU.
        Result<GpuTiming> read(VkDevice device, uint32_t slot)
        {
            if (!_pool)
                return GpuTiming{};

            const uint32_t count = _counts[slot];
            const auto result =
                vkGetQueryPoolResults(device, _pool, _stride * slot, count, count * sizeof(uint64_t),
                                      _ticks.data(), sizeof(uint64_t), VK_QUERY_RESULT_64_BIT);
            if (result == VK_NOT_READY)
                return GpuTiming{};
            EX_TRY(checkResult(result, "vkGetQueryPoolResults"));
            auto intervals = std::span(_intervals).first(count - 1);
            const auto total = split(std::span(_ticks).first(count), intervals, _validBits, _period);
            return GpuTiming{total, intervals};
        }

        void shutdown(VkDevice device)
        {
            vkDestroyQueryPool(device, _pool, nullptr);
            _pool = VK_NULL_HANDLE;
        }

      private:
        VkQueryPool _pool{};
        uint32_t _stride{};
        std::vector<uint32_t> _counts;
        std::vector<uint64_t> _ticks;
        std::vector<double> _intervals;
        uint32_t _validBits{};
        double _period{};
    };
} // namespace Eugenix::Vulkan
