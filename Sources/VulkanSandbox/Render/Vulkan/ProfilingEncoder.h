#pragma once

#include "DebugUtils.h"
#include "Result.h"

#include <span>
#include <utility>

namespace Eugenix::Vulkan
{
    // One 64-bit value per query. Slots follow the submission fences, not swapchain images.
    class GpuQueryPool
    {
      public:
        GpuQueryPool() = default;
        ~GpuQueryPool() { shutdown(); }
        GpuQueryPool(const GpuQueryPool&) = delete;
        GpuQueryPool& operator=(const GpuQueryPool&) = delete;

        GpuQueryPool(GpuQueryPool&& other) noexcept { *this = std::move(other); }

        GpuQueryPool& operator=(GpuQueryPool&& other) noexcept
        {
            if (this != &other)
            {
                shutdown();
                _device = std::exchange(other._device, VK_NULL_HANDLE);
                _handle = std::exchange(other._handle, VK_NULL_HANDLE);
                _type = other._type;
                _slots = std::exchange(other._slots, 0);
                _stride = std::exchange(other._stride, 0);
            }
            return *this;
        }

        explicit operator bool() const { return _handle != VK_NULL_HANDLE; }
        uint32_t stride() const { return _stride; }

        [[nodiscard]] Status initialize(VkDevice device, VkQueryType type, uint32_t slots, uint32_t stride = 1)
        {
            if (_handle || !device || !slots || !stride || slots > UINT32_MAX / stride)
                return fail(ErrorKind::InvalidState, "Invalid GPU query pool dimensions or device");
            if (type != VK_QUERY_TYPE_TIMESTAMP && type != VK_QUERY_TYPE_OCCLUSION &&
                type != VK_QUERY_TYPE_MESH_PRIMITIVES_GENERATED_EXT &&
                type != VK_QUERY_TYPE_ACCELERATION_STRUCTURE_COMPACTED_SIZE_KHR)
                return fail(ErrorKind::Unsupported, "Unsupported GPU query type");

            VkQueryPoolCreateInfo info{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            info.queryType = type;
            info.queryCount = slots * stride;
            VkQueryPool handle{};
            EX_TRY(checkResult(vkCreateQueryPool(device, &info, nullptr, &handle), "vkCreateQueryPool"));
            _device = device;
            _handle = handle;
            _type = type;
            _slots = slots;
            _stride = stride;
            return {};
        }

        void shutdown()
        {
            if (_handle)
                vkDestroyQueryPool(_device, _handle, nullptr);
            _handle = VK_NULL_HANDLE;
            _device = VK_NULL_HANDLE;
            _slots = _stride = 0;
        }

        // Read a written prefix after the slot fence. Only consume the output when true.
        [[nodiscard]] Result<bool> read(uint32_t slot, std::span<uint64_t> values) const
        {
            if (!contains(slot, values.size()))
                return fail(ErrorKind::InvalidState, "Invalid GPU query read range");
            const auto result = vkGetQueryPoolResults(_device, _handle, slot * _stride, uint32_t(values.size()),
                                                      values.size_bytes(), values.data(), sizeof(uint64_t),
                                                      VK_QUERY_RESULT_64_BIT);
            if (result == VK_NOT_READY)
                return false;
            EX_TRY(checkResult(result, "vkGetQueryPoolResults"));
            return true;
        }

      private:
        friend class ProfilingEncoder;

        bool contains(uint32_t slot, size_t count) const
        {
            return slot < _slots && count && count <= _stride;
        }

        VkDevice _device{};
        VkQueryPool _handle{};
        VkQueryType _type{};
        uint32_t _slots{}, _stride{};
    };

    class ProfilingEncoder
    {
      public:
        explicit ProfilingEncoder(VkCommandBuffer commands) : _commands(commands) {}

        // Reset outside rendering. A temporal mesh pass can use both queries in a slot.
        [[nodiscard]] Status reset(const GpuQueryPool& pool, uint32_t slot, uint32_t count) const
        {
            if (!_commands || !pool.contains(slot, count))
                return fail(ErrorKind::InvalidState, "Invalid GPU query reset range");
            vkCmdResetQueryPool(_commands, pool._handle, slot * pool._stride, count);
            return {};
        }

        [[nodiscard]] Status timestamp(const GpuQueryPool& pool, uint32_t slot, uint32_t index,
                                       VkPipelineStageFlagBits stage) const
        {
            if (!_commands || pool._type != VK_QUERY_TYPE_TIMESTAMP || slot >= pool._slots || index >= pool._stride)
                return fail(ErrorKind::InvalidState, "Invalid GPU timestamp");
            vkCmdWriteTimestamp(_commands, stage, pool._handle, slot * pool._stride + index);
            return {};
        }

        // The draw stays inside the same rendering scope, including on an early Status return.
        template<class Draw>
        [[nodiscard]] Status measure(const GpuQueryPool& pool, uint32_t slot, uint32_t index, Draw&& draw) const
        {
            if (!_commands || slot >= pool._slots || index >= pool._stride ||
                (pool._type != VK_QUERY_TYPE_OCCLUSION && pool._type != VK_QUERY_TYPE_MESH_PRIMITIVES_GENERATED_EXT))
                return fail(ErrorKind::InvalidState, "Invalid GPU draw query");
            const uint32_t query = slot * pool._stride + index;
            vkCmdBeginQuery(_commands, pool._handle, query, 0);
            Status status = draw();
            vkCmdEndQuery(_commands, pool._handle, query);
            return status;
        }

        [[nodiscard]] Status compactSize(const GpuQueryPool& pool, VkAccelerationStructureKHR blas,
                                         PFN_vkCmdWriteAccelerationStructuresPropertiesKHR write) const
        {
            if (!blas || !write || pool._type != VK_QUERY_TYPE_ACCELERATION_STRUCTURE_COMPACTED_SIZE_KHR)
                return fail(ErrorKind::InvalidState, "Invalid BLAS compact size query");
            EX_TRY(reset(pool, 0, 1));
            write(_commands, 1, &blas, pool._type, pool._handle, 0);
            return {};
        }

        // A single primary command buffer is recorded at a time. Close labels on early returns too.
        class Labels
        {
          public:
            explicit Labels(DebugUtils& debug) : _debug(debug) {}
            Labels(const Labels&) = delete;
            Labels& operator=(const Labels&) = delete;
            ~Labels() { finish(); }

            void finish()
            {
                if (_debug._active)
                {
                    _debug._end(_debug._active);
                    _debug._active = VK_NULL_HANDLE;
                }
            }

          private:
            DebugUtils& _debug;
        };

        void pass(DebugUtils& debug, const char* name) const
        {
            if (!_commands || !name || !debug._begin || !debug._end)
                return;
            if (debug._active)
                debug._end(debug._active);
            VkDebugUtilsLabelEXT label{VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT};
            label.pLabelName = name;
            label.color[0] = 0.18f;
            label.color[1] = 0.58f;
            label.color[2] = 0.85f;
            label.color[3] = 1.f;
            debug._begin(_commands, &label);
            debug._active = _commands;
        }

      private:
        VkCommandBuffer _commands{};
    };
}
