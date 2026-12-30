#include "Render/Vulkan/AccelerationStructure.h"
#include "Render/Vulkan/Context.h"
#include "App/Window.h"

#include <cstdio>
#include <type_traits>

using namespace Eugenix::Vulkan;

static_assert(!std::is_copy_constructible_v<AccelerationStructure>);
static_assert(std::is_nothrow_move_constructible_v<AccelerationStructure>);
static_assert(std::is_nothrow_move_assignable_v<AccelerationStructure>);
static_assert(!std::is_copy_constructible_v<AccelerationBuffer>);
static_assert(!std::is_copy_constructible_v<AccelerationBuild>);

#define CHECK(expression) \
    do { \
        if (!(expression)) { \
            std::fprintf(stderr, "Acceleration check failed at line %d: %s\n", __LINE__, #expression); \
            return false; \
        } \
    } while (false)

namespace
{
    constexpr auto bottom = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
    constexpr auto top = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;

    uint32_t live(VkDevice device)
    {
        Memory::Snapshot snapshot;
        Memory::Tracker::read(device, snapshot);
        return snapshot.totals.live.count;
    }

    VKAPI_ATTR VkResult VKAPI_CALL rejectCreate(VkDevice, const VkAccelerationStructureCreateInfoKHR*,
                                               const VkAllocationCallbacks*, VkAccelerationStructureKHR*)
    {
        return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    }

    VKAPI_ATTR VkDeviceAddress VKAPI_CALL missingAddress(VkDevice, const VkAccelerationStructureDeviceAddressInfoKHR*)
    {
        return 0;
    }

    bool checkRollback(const VulkanDeviceInfo& vk)
    {
        auto failing = vk;
        AccelerationStructure target;
        CHECK(!target.init(vk, bottom, 0));
        CHECK(!target.init(vk, VK_ACCELERATION_STRUCTURE_TYPE_GENERIC_KHR, 4096));
        failing.dispatch.acceleration.create = rejectCreate;
        const auto result = target.init(failing, bottom, 4096);
        CHECK(!result && result.error().result == VK_ERROR_OUT_OF_DEVICE_MEMORY);
        CHECK(!target && !target.allocationBytes() && !live(vk.device));

        failing.dispatch.acceleration.create = vk.dispatch.acceleration.create;
        failing.dispatch.acceleration.getAddress = missingAddress;
        CHECK(!target.init(failing, bottom, 4096));
        CHECK(!target && !target.address() && !live(vk.device));
        CHECK(target.init(vk, bottom, 4096) && live(vk.device) == 1);
        return true;
    }

    bool checkOwnership(const VulkanDeviceInfo& vk)
    {
        AccelerationStructure original;
        CHECK(original.init(vk, bottom, 1024 * 1024));
        const auto handle = original.handle();
        const auto address = original.address();
        CHECK(handle && address && original.storageAddress() && original.allocationBytes() >= original.size());
        CHECK(!original.init(vk, top, 1024));
        CHECK(!original.compactDestination(vk, 0));
        CHECK(!original.compactDestination(vk, original.size()));
        CHECK(original.fits(vk.device, bottom, original.size()));
        CHECK(!original.fits(vk.device, top, 1));
        CHECK(!original.fits(vk.device, bottom, original.size() + 1));
        CHECK(!original.fits(VK_NULL_HANDLE, bottom, 1));
        CHECK(live(vk.device) == 1);

        // Only exercise ownership here. The Bistro tests record and submit actual compact copies.
        auto pending = original.compactDestination(vk, 4096);
        CHECK(pending && live(vk.device) == 2);
        CHECK(original.handle() == handle && original.address() == address);
        const auto destination = pending->handle();
        const auto newAddress = pending->address();
        AccelerationStructure moved(std::move(*pending));
        CHECK(!*pending && !pending->address() && !pending->allocationBytes());
        original = std::move(moved);
        CHECK(!moved && !moved.address() && !moved.size());
        CHECK(original.handle() == destination && original.address() == newAddress && live(vk.device) == 1);
        return true;
    }

    bool checkBuild(const VulkanDeviceInfo& vk)
    {
        AccelerationStructure target;
        AccelerationBuild plan;
        CHECK(!plan.prepare(vk, target, top, 0));
        VkAccelerationStructureGeometryKHR instances{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
        instances.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
        instances.geometry.instances.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
        plan.append(instances, 1);
        CHECK(plan.prepare(vk, target, top, VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR));
        const auto handle = target.handle();
        CHECK(plan.info.dstAccelerationStructure == handle && plan.ranges().size() == 1);
        CHECK(plan.prepare(vk, target, top, VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR));
        CHECK(target.handle() == handle && live(vk.device) == 1);

        AccelerationStructure wrongType;
        CHECK(wrongType.init(vk, bottom, target.size()));
        CHECK(!plan.prepare(vk, wrongType, top, 0));
        CHECK(live(vk.device) == 2);
        return true;
    }

    bool checkBuffers(const VulkanDeviceInfo& vk)
    {
        AccelerationBuffer scratch;
        CHECK(!scratch.init(vk, 0, 256) && !scratch.init(vk, 32, 0));
        CHECK(!scratch.init(vk, 32, 3) && !scratch.init(vk, UINT64_MAX, 256));
        CHECK(!live(vk.device));
        CHECK(scratch.init(vk, 1234, 4096) && scratch.address() && scratch.address() % 4096 == 0);
        CHECK(scratch.size() == 1234 + 4095 && scratch.allocationBytes() >= scratch.size());
        CHECK(!scratch.init(vk, 1024, 256));
        const auto address = scratch.address();
        AccelerationBuffer other;
        other.swap(scratch);
        CHECK(!scratch.address() && !scratch.size() && other.address() == address);
        if (vk.enabled.clusterAcceleration)
            CHECK(scratch.init(vk, 8192, 256, AccelerationBuffer::Usage::Clusters));
        return true;
    }

    int run(const Eugenix::Window& window)
    {
        VulkanDeviceContext context;
        VulkanConfig request;
        request.apiVersion = VK_API_VERSION_1_3;
        request.rayQuery = true;
        request.clusterAcceleration = true;
        if (!context.initialize(window, request, DeviceDiagnostics::Off))
            return 1;
        const auto& vk = context.info();
        if (!vk.enabled.rayQuery)
            return 77;
        Memory::Tracker::attach(vk.device);
        const bool passed = checkRollback(vk) && checkOwnership(vk) && checkBuild(vk) && checkBuffers(vk);
        const auto stats = Memory::Tracker::detach(vk.device);
        std::printf("Acceleration resources | %llu created | %llu released | %u live\n",
                    stats.created, stats.released, stats.live.count);
        return passed && stats.created && stats.created == stats.released && !stats.live.count && !stats.live.bytes
                   ? 0 : 1;
    }
}

int main()
{
    Eugenix::Window window;
    if (!window.Init({"Acceleration structures", 320, 240, true}))
        return 1;
    const auto result = run(window);
    window.Shutdown();
    return result;
}
