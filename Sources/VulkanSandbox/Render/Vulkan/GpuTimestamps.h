#pragma once

#include "DeviceInfo.h"
#include "ProfilingEncoder.h"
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
        Status initialize(const VulkanDeviceInfo& vk, uint32_t frameCount, uint32_t maxCheckpoints = 0)
        {
            if (_pool || !frameCount || maxCheckpoints > UINT32_MAX - 2)
                return fail(ErrorKind::InvalidState, "Invalid GPU timestamp capacity");
            if (vk.graphicsFamily >= vk.queues.size())
                return fail(ErrorKind::InvalidState, "Invalid graphics queue family");

            _validBits = vk.queues[vk.graphicsFamily].timestampValidBits;
            _period = vk.properties.limits.timestampPeriod;
            if (!_validBits || _period <= 0)
                return {};

            const uint32_t stride = maxCheckpoints + 2;
            EX_TRY(_pool.initialize(vk.device, VK_QUERY_TYPE_TIMESTAMP, frameCount, stride));
            _slots.assign(frameCount, {});
            _ticks.resize(stride);
            _intervals.resize(stride - 1);
            return {};
        }

        bool supported() const { return bool(_pool); }

        [[nodiscard]] Status begin(VkCommandBuffer cmd, uint32_t slot)
        {
            if (!_pool)
                return {};
            if (slot >= _slots.size() || _slots[slot].commands)
                return fail(ErrorKind::InvalidState, "Invalid GPU timestamp begin");
            const ProfilingEncoder encoder(cmd);
            EX_TRY(encoder.reset(_pool, slot, _pool.stride()));
            EX_TRY(encoder.timestamp(_pool, slot, 0, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT));
            _slots[slot] = {cmd, 1};
            return {};
        }

        // Reserve the last query for the end of the frame. Never read reset, unwritten queries.
        [[nodiscard]] Status checkpoint(VkCommandBuffer cmd, uint32_t slot)
        {
            if (!_pool || _pool.stride() == 2)
                return {};
            return append(cmd, slot, false);
        }

        [[nodiscard]] Status end(VkCommandBuffer cmd, uint32_t slot)
        {
            if (!_pool)
                return {};
            return append(cmd, slot, true);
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
        Result<GpuTiming> read(uint32_t slot)
        {
            if (!_pool)
                return GpuTiming{};
            if (slot >= _slots.size() || _slots[slot].commands || _slots[slot].count < 2)
                return fail(ErrorKind::InvalidState, "Incomplete GPU timestamp slot");

            const uint32_t count = _slots[slot].count;
            auto ticks = std::span(_ticks).first(count);
            bool ready{};
            EX_ASSIGN(ready, _pool.read(slot, ticks));
            if (!ready)
                return GpuTiming{};
            auto intervals = std::span(_intervals).first(count - 1);
            const auto total = split(ticks, intervals, _validBits, _period);
            return GpuTiming{total, intervals};
        }

        void shutdown()
        {
            _pool.shutdown();
            _slots.clear();
        }

      private:
        struct Slot
        {
            VkCommandBuffer commands{};
            uint32_t count{};
        };

        Status append(VkCommandBuffer cmd, uint32_t slot, bool last)
        {
            if (!cmd || slot >= _slots.size() || _slots[slot].commands != cmd)
                return fail(ErrorKind::InvalidState, "GPU timestamp outside its recording");
            auto& current = _slots[slot];
            if (!last && current.count >= _pool.stride() - 1)
                return fail(ErrorKind::InvalidState, "GPU timestamp checkpoint capacity exceeded");
            EX_TRY(ProfilingEncoder(cmd).timestamp(_pool, slot, current.count, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT));
            ++current.count;
            if (last)
                current.commands = VK_NULL_HANDLE;
            return {};
        }

        GpuQueryPool _pool;
        std::vector<Slot> _slots;
        std::vector<uint64_t> _ticks;
        std::vector<double> _intervals;
        uint32_t _validBits{};
        double _period{};
    };
} // namespace Eugenix::Vulkan
