#pragma once

#include "Buffer.h"

#include <vector>

namespace Eugenix::Vulkan
{
    // One handle and its dedicated storage. The caller must retire GPU users before replacement.
    class AccelerationStructure
    {
      public:
        AccelerationStructure() = default;
        ~AccelerationStructure();
        AccelerationStructure(const AccelerationStructure&) = delete;
        AccelerationStructure& operator=(const AccelerationStructure&) = delete;
        AccelerationStructure(AccelerationStructure&& other) noexcept { swap(other); }
        AccelerationStructure& operator=(AccelerationStructure&& other) noexcept;

        [[nodiscard]] Status init(const VulkanDeviceInfo& vk, VkAccelerationStructureTypeKHR type,
                                  VkDeviceSize bytes);
        [[nodiscard]] Result<AccelerationStructure> compactDestination(const VulkanDeviceInfo& vk,
                                                                       VkDeviceSize bytes) const;
        explicit operator bool() const { return _handle != VK_NULL_HANDLE; }
        VkAccelerationStructureKHR handle() const { return _handle; }
        VkDeviceAddress address() const { return _address; }
        // NV cluster assembly writes the backing buffer directly.
        VkDeviceAddress storageAddress() const { return _storage.address(); }
        VkDeviceSize size() const { return _storage.size(); }
        VkDeviceSize allocationBytes() const { return _storage.allocationBytes(); }

        bool fits(VkDevice device, VkAccelerationStructureTypeKHR type, VkDeviceSize bytes) const;

      private:
        void swap(AccelerationStructure& other) noexcept;

        Buffer _storage;
        VkAccelerationStructureKHR _handle{};
        VkAccelerationStructureTypeKHR _type{};
        VkDeviceAddress _address{};
        PFN_vkDestroyAccelerationStructureKHR _destroy{};
    };

    // Both scratch and implicit CLAS destinations need aligned device addresses.
    class AccelerationBuffer
    {
      public:
        enum class Usage { Scratch, Clusters };

        [[nodiscard]] Status init(const VulkanDeviceInfo& vk, VkDeviceSize bytes, VkDeviceSize alignment,
                                  Usage usage = Usage::Scratch);
        void swap(AccelerationBuffer& other) noexcept;
        VkDeviceAddress address() const { return _address; }
        VkDeviceSize size() const { return _storage.size(); }
        VkDeviceSize allocationBytes() const { return _storage.allocationBytes(); }

      private:
        Buffer _storage;
        VkDeviceAddress _address{};
    };

    // Geometry extensions referenced by pNext remain owned by the scene until recording.
    struct AccelerationBuild
    {
        VkAccelerationStructureBuildGeometryInfoKHR info{
            VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
        VkDeviceSize scratchSize{};

        AccelerationBuild() = default;
        AccelerationBuild(const AccelerationBuild&) = delete;
        AccelerationBuild& operator=(const AccelerationBuild&) = delete;

        std::span<const VkAccelerationStructureBuildRangeInfoKHR> ranges() const { return _ranges; }

        void append(const VkAccelerationStructureGeometryKHR& entry, uint32_t primitives);
        [[nodiscard]] Status prepare(const VulkanDeviceInfo& vk, AccelerationStructure& target,
                                     VkAccelerationStructureTypeKHR type, VkBuildAccelerationStructureFlagsKHR flags);

      private:
        std::vector<VkAccelerationStructureGeometryKHR> _geometry;
        std::vector<VkAccelerationStructureBuildRangeInfoKHR> _ranges;
    };
}
