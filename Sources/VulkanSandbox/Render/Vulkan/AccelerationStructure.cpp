#include "AccelerationStructure.h"

#include <bit>
#include <utility>

namespace Eugenix::Vulkan
{
    AccelerationStructure::~AccelerationStructure()
    {
        if (_handle)
            _destroy(_storage.deviceHandle(), _handle, nullptr);
        // Buffer releases its allocation after the acceleration structure has been destroyed.
    }

    void AccelerationStructure::swap(AccelerationStructure& other) noexcept
    {
        _storage.swap(other._storage);
        std::swap(_handle, other._handle);
        std::swap(_address, other._address);
        std::swap(_type, other._type);
        std::swap(_destroy, other._destroy);
    }

    AccelerationStructure& AccelerationStructure::operator=(AccelerationStructure&& other) noexcept
    {
        if (this != &other)
        {
            AccelerationStructure previous(std::move(other));
            swap(previous);
        }
        return *this;
    }

    bool AccelerationStructure::fits(VkDevice device, VkAccelerationStructureTypeKHR type, VkDeviceSize bytes) const
    {
        return _handle && _storage.deviceHandle() == device && _type == type && bytes && size() >= bytes;
    }

    Status AccelerationStructure::init(const VulkanDeviceInfo& vk, VkAccelerationStructureTypeKHR type,
                                       VkDeviceSize bytes)
    {
        if (_handle || !vk.device || !bytes || bytes > SIZE_MAX ||
            (type != VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR &&
             type != VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR))
            return fail(ErrorKind::InvalidState, "Invalid acceleration structure initialization");
        const auto& api = vk.dispatch.acceleration;
        if (!vk.enabled.rayQuery || !api)
            return fail(ErrorKind::Unsupported, "Acceleration structures unavailable");

        AccelerationStructure candidate;
        constexpr auto usage = VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT |
                               VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR;
        EX_TRY(candidate._storage.init(vk, size_t(bytes), usage, nullptr, BufferMemory::DeviceLocal));
        VkAccelerationStructureCreateInfoKHR info{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR};
        info.type = type;
        info.buffer = candidate._storage.handle();
        info.size = bytes;
        VkAccelerationStructureKHR handle{};
        EX_TRY(checkResult(api.create(vk.device, &info, nullptr, &handle), "vkCreateAccelerationStructureKHR"));
        candidate._destroy = api.destroy;
        candidate._handle = handle;
        candidate._type = type;

        VkAccelerationStructureDeviceAddressInfoKHR query{
            VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR};
        query.accelerationStructure = handle;
        candidate._address = api.getAddress(vk.device, &query);
        if (!candidate._address)
            return fail(ErrorKind::InvalidState, "Missing acceleration structure address");
        swap(candidate);
        return {};
    }

    Result<AccelerationStructure> AccelerationStructure::compactDestination(const VulkanDeviceInfo& vk,
                                                                            VkDeviceSize bytes) const
    {
        if (!_handle || _storage.deviceHandle() != vk.device)
            return fail(ErrorKind::InvalidState, "Invalid acceleration structure compaction source");
        if (!bytes || bytes >= size())
            return fail(ErrorKind::Unsupported, "no size reduction");

        AccelerationStructure destination;
        EX_TRY(destination.init(vk, _type, bytes));
        if (destination.allocationBytes() >= allocationBytes())
            return fail(ErrorKind::Unsupported, "no allocation reduction");
        return destination;
    }

    Status AccelerationBuffer::init(const VulkanDeviceInfo& vk, VkDeviceSize bytes, VkDeviceSize alignment, Usage usage)
    {
        if (_storage.handle() || !vk.device || !bytes || !std::has_single_bit(alignment) ||
            bytes > SIZE_MAX - (alignment - 1))
            return fail(ErrorKind::InvalidState, "Invalid acceleration buffer size or alignment");
        if (!vk.enabled.rayQuery || (usage == Usage::Clusters && !vk.enabled.clusterAcceleration))
            return fail(ErrorKind::Unsupported, "Acceleration buffer unavailable");

        const auto flags = usage == Usage::Scratch ? VK_BUFFER_USAGE_STORAGE_BUFFER_BIT
                                                   : VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR;
        const auto mask = alignment - 1;
        Buffer candidate;
        EX_TRY(candidate.init(vk, size_t(bytes + mask), VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | flags,
                              nullptr, BufferMemory::DeviceLocal));
        const auto base = candidate.address();
        if (!base || base > UINT64_MAX - mask)
            return fail(ErrorKind::InvalidState, "Invalid acceleration buffer address");
        _address = (base + mask) & ~mask;
        _storage.swap(candidate);
        return {};
    }

    void AccelerationBuffer::swap(AccelerationBuffer& other) noexcept
    {
        _storage.swap(other._storage);
        std::swap(_address, other._address);
    }

    void AccelerationBuild::append(const VkAccelerationStructureGeometryKHR& entry, uint32_t primitives)
    {
        info = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
        scratchSize = 0;
        _geometry.push_back(entry);
        _ranges.push_back({primitives, 0, 0, 0});
    }

    Status AccelerationBuild::prepare(const VulkanDeviceInfo& vk, AccelerationStructure& target,
                                      VkAccelerationStructureTypeKHR type, VkBuildAccelerationStructureFlagsKHR flags)
    {
        if (!vk.device || _geometry.empty() || _geometry.size() > UINT32_MAX ||
            (type != VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR &&
             type != VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR))
            return fail(ErrorKind::InvalidState, "Invalid acceleration structure geometry ranges");
        if (!vk.enabled.rayQuery || !vk.dispatch.acceleration)
            return fail(ErrorKind::Unsupported, "Acceleration structure build unavailable");

        VkAccelerationStructureBuildGeometryInfoKHR build{
            VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
        build.type = type;
        build.flags = flags;
        build.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
        build.geometryCount = uint32_t(_geometry.size());
        build.pGeometries = _geometry.data();
        std::vector<uint32_t> counts;
        counts.reserve(_ranges.size());
        for (const auto& range : _ranges)
            counts.push_back(range.primitiveCount);
        VkAccelerationStructureBuildSizesInfoKHR sizes{
            VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
        vk.dispatch.acceleration.getSizes(vk.device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,
                                          &build, counts.data(), &sizes);

        if (!target)
            EX_TRY(target.init(vk, type, sizes.accelerationStructureSize));
        else if (!target.fits(vk.device, type, sizes.accelerationStructureSize))
            return fail(ErrorKind::InvalidState, "Incompatible acceleration structure rebuild target");

        build.dstAccelerationStructure = target.handle();
        info = build;
        scratchSize = sizes.buildScratchSize;
        return {};
    }
}
