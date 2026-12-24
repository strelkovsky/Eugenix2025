// No Vulkan loader, driver or real device. Only injected functions may run here.
#include "../Render/Vulkan/DeviceFault.h"
#include <cstring>

namespace
{
    namespace fs = std::filesystem;
    using Eugenix::Vulkan::DeviceFault;

    int failures{}, calls{};
    enum class Scenario { Complete, Oversized, NoBinary, FailedCounts, FailedDetails };
    Scenario scenario{};
    const void* reached{};

    void check(bool valid, const char* message)
    {
        if (!valid)
        {
            std::fprintf(stderr, "FAILED: %s\n", message);
            ++failures;
        }
    }

    VKAPI_ATTR VkResult VKAPI_CALL query(VkDevice, VkDeviceFaultCountsEXT* counts, VkDeviceFaultInfoEXT* info)
    {
        ++calls;
        check(counts->sType == VK_STRUCTURE_TYPE_DEVICE_FAULT_COUNTS_EXT, "counts type");
        if (!info)
        {
            if (scenario == Scenario::FailedCounts)
                return VK_ERROR_OUT_OF_HOST_MEMORY;
            counts->addressInfoCount = 1;
            counts->vendorInfoCount = 1;
            counts->vendorBinarySize = scenario == Scenario::Oversized ? UINT64_MAX :
                                       scenario == Scenario::NoBinary ? 0 : 4;
            return VK_SUCCESS;
        }

        check(info->sType == VK_STRUCTURE_TYPE_DEVICE_FAULT_INFO_EXT, "fault info type");
        if (scenario == Scenario::FailedDetails)
            return VK_ERROR_OUT_OF_HOST_MEMORY;
        if (counts->addressInfoCount != 1 || counts->vendorInfoCount != 1 ||
            !info->pAddressInfos || !info->pVendorInfos)
            return VK_ERROR_UNKNOWN;
        std::memcpy(info->description, "Mock GPU fault", sizeof("Mock GPU fault"));
        info->pAddressInfos[0] = {VK_DEVICE_FAULT_ADDRESS_TYPE_WRITE_INVALID_EXT, 0x12340000, 256};
        auto& vendor = info->pVendorInfos[0];
        std::memcpy(vendor.description, "Synthetic fault", sizeof("Synthetic fault"));
        vendor.vendorFaultCode = 0xb;
        vendor.vendorFaultData = 0x21;
        if (scenario == Scenario::Complete)
        {
            if (!info->pVendorBinaryData || counts->vendorBinarySize != 4)
                return VK_ERROR_UNKNOWN;
            std::memcpy(info->pVendorBinaryData, "A\0B\n", 4);
        }
        else
            check(!info->pVendorBinaryData && !counts->vendorBinarySize, "binary must be skipped");
        return scenario == Scenario::Oversized ? VK_INCOMPLETE : VK_SUCCESS;
    }

    VKAPI_ATTR void VKAPI_CALL marker(VkCommandBuffer, const void* id)
    {
        reached = id;
    }

    VKAPI_ATTR void VKAPI_CALL checkpoints(VkQueue, uint32_t* count, VkCheckpointDataNV* data)
    {
        check(*count >= 2 && data[0].sType == VK_STRUCTURE_TYPE_CHECKPOINT_DATA_NV, "checkpoint capacity");
        *count = scenario == Scenario::Oversized ? 2 : 1;
        data[0].stage = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
        data[0].pCheckpointMarker = const_cast<void*>(reached);
        data[1].stage = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
        data[1].pCheckpointMarker = reinterpret_cast<void*>(1); // Expired after ring wrap.
    }

    std::string read(const fs::path& file)
    {
        std::ifstream in(file, std::ios::binary);
        return {std::istreambuf_iterator<char>(in), {}};
    }

    void exercise(const fs::path& root, Scenario test, bool supported = true)
    {
        scenario = test;
        calls = 0;
        DeviceFault diagnostics;
        DeviceFault::Functions api;
        if (supported)
            api = {query, marker, checkpoints};
        diagnostics.attach({}, {}, api, supported && test != Scenario::NoBinary);
        VkPhysicalDeviceProperties gpu{};
        gpu.apiVersion = VK_API_VERSION_1_3;
        std::memcpy(gpu.deviceName, "Simulated GPU", sizeof("Simulated GPU"));
        diagnostics.beginFrame(0);
        if (test == Scenario::Oversized)
            for (int i = 0; i < 130; ++i)
                diagnostics.mark({}, "Earlier pass");
        diagnostics.mark({}, "Ray shadows");
        const auto gpuProgress = reached;
        diagnostics.submitted();
        diagnostics.presented();
        diagnostics.beginFrame(1);
        diagnostics.mark({}, "Bloom");
        reached = gpuProgress;
        diagnostics.capture(VK_SUCCESS, "success", "test", gpu, root);
        diagnostics.capture(VK_ERROR_OUT_OF_DATE_KHR, "resize", "test", gpu, root);
        std::error_code ec;
        check(!diagnostics.lost() && !calls && !fs::exists(root, ec), "healthy device queried");
        diagnostics.capture(VK_ERROR_DEVICE_LOST, "vkQueueSubmit2", "81 - Bistro (synthetic)", gpu, root);
        diagnostics.capture(VK_ERROR_DEVICE_LOST, "vkDeviceWaitIdle", "test", gpu, root);
        check(diagnostics.lost() && calls == (!supported ? 0 : test == Scenario::FailedCounts ? 1 : 2),
              "unexpected query count");

        int reports = 0;
        for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
        {
            const auto& entry = *it;
            ++reports;
            const auto report = read(entry.path() / "report.txt");
            const auto dump = entry.path() / "vendor.bin";
            check(report.contains("VK_ERROR_DEVICE_LOST in vkQueueSubmit2") && !report.contains("vkDeviceWaitIdle"),
                  "first failure lost");
            check(report.contains("CPU frame: 2 slot: 1") && report.contains("Last successful submit: 1") &&
                  report.contains("Last CPU recording marker: Bloom") && report.contains("frame 1 Ray shadows"), "CPU progress");
            if (supported)
                check(report.contains("stage 0x800 marker #") &&
                      (test == Scenario::Oversized ? report.contains("marker #131 frame 1 Ray shadows") &&
                       report.contains("unknown or expired") : report.contains("marker #1 frame 1 Ray shadows")),
                      "GPU progress must resolve independently from CPU recording");
            if (!supported)
                check(report.contains("VK_EXT_device_fault unavailable"), "no extension fallback");
            else if (test == Scenario::FailedCounts || test == Scenario::FailedDetails)
                check(report.contains(test == Scenario::FailedCounts ? "counts failed" : "details failed"),
                      "missing driver query error");
            else
                check(report.contains("invalid write GPU VA 0x12340000 precision 256") &&
                      report.contains("Synthetic fault code 0xb data 0x21"), "address or vendor detail");
            if (test == Scenario::Oversized)
                check(report.contains("VK_INCOMPLETE") && report.contains("binary omitted"), "partial report");
            if (supported && test == Scenario::Complete)
                check(read(dump) == std::string("A\0B\n", 4), "binary contents");
            else
                check(!fs::exists(dump, ec), "unexpected binary");
        }
        check(reports == 1, "expected exactly one report");
    }
}

int main()
{
    const auto root = fs::path("DeviceFaultChecks-" + std::to_string(_getpid()) + "-" +
                               std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    exercise(root / "complete", Scenario::Complete);
    exercise(root / "text", Scenario::NoBinary);
    exercise(root / "limit", Scenario::Oversized);
    exercise(root / "counts", Scenario::FailedCounts);
    exercise(root / "details", Scenario::FailedDetails);
    exercise(root / "unavailable", Scenario::NoBinary, false);
    // A regular file in place of the destination directory simulates a failed report write.
    const auto blocked = root / "blocked";
    std::ofstream(blocked) << "unchanged";
    DeviceFault diagnostics;
    diagnostics.attach({}, {}, {query}, true);
    calls = 0;
    diagnostics.capture(VK_ERROR_DEVICE_LOST, "vkDeviceWaitIdle", "test", {}, blocked);
    check(diagnostics.lost() && !calls && read(blocked) == "unchanged", "unwritable destination");
    return failures ? 1 : 0;
}
