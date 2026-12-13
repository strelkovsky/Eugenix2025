#pragma once

#include "Result.h"
#include <cstdint>
#include <optional>
#include <vector>

namespace Eugenix::Vulkan
{
    // One pair of queries per frame slot. Both submission paths support core Vulkan 1.0 timestamps.
    class GpuTimestamps
    {
      public:
        Result<> initialize(VkPhysicalDevice gpu, VkDevice device, uint32_t family, uint32_t frameCount)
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
            info.queryCount = 2 * frameCount;
            VkQueryPool pool{};
            EX_TRY(checkResult(vkCreateQueryPool(device, &info, nullptr, &pool), "vkCreateQueryPool"));
            _pool = pool;
            return {};
        }

        bool supported() const
        {
            return _pool != VK_NULL_HANDLE;
        }

        void begin(VkCommandBuffer cmd, uint32_t slot) const
        {
            if (!_pool)
                return;
            vkCmdResetQueryPool(cmd, _pool, 2 * slot, 2);
            vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, _pool, 2 * slot);
        }

        void end(VkCommandBuffer cmd, uint32_t slot) const
        {
            if (_pool)
                vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, _pool, 2 * slot + 1);
        }

        // Unsigned subtraction also covers rollover when all 64 bits are valid.
        static constexpr double milliseconds(uint64_t start, uint64_t finish, uint32_t bits, double period)
        {
            const uint64_t mask = bits == 64 ? UINT64_MAX : (uint64_t{1} << bits) - 1;
            return double((finish - start) & mask) * period / 1'000'000.0;
        }

        // The slot fence has already signaled. Never introduce a second wait on the CPU.
        Result<std::optional<double>> read(VkDevice device, uint32_t slot) const
        {
            if (!_pool)
                return std::nullopt;

            uint64_t ticks[2]{};
            const auto result = vkGetQueryPoolResults(device, _pool, 2 * slot, 2, sizeof(ticks), ticks,
                                                      sizeof(uint64_t), VK_QUERY_RESULT_64_BIT);
            if (result == VK_NOT_READY)
                return std::nullopt;
            EX_TRY(checkResult(result, "vkGetQueryPoolResults"));
            return milliseconds(ticks[0], ticks[1], _validBits, _period);
        }

        void shutdown(VkDevice device)
        {
            vkDestroyQueryPool(device, _pool, nullptr);
            _pool = VK_NULL_HANDLE;
        }

      private:
        VkQueryPool _pool{};
        uint32_t _validBits{};
        double _period{};
    };
} // namespace Eugenix::Vulkan
