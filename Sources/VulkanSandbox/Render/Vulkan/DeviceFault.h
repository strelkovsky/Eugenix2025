#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <new>
#include <process.h>
#include <string_view>
#include <vulkan/vulkan.h>

namespace Eugenix::Vulkan
{
    // One instance per device. The entry points are injected so the reporting path can be
    // tested without ever asking a healthy Vulkan device for fault information.
    class DeviceFault
    {
        using Path = std::filesystem::path;

      public:
        struct Functions
        {
            PFN_vkGetDeviceFaultInfoEXT query{};
            PFN_vkCmdSetCheckpointNV mark{};
            PFN_vkGetQueueCheckpointDataNV checkpoints{};
        };

        void attach(VkDevice device, VkQueue queue, Functions functions, bool binary)
        {
            _device = device;
            _queue = queue;
            _api = functions;
            _binary = binary;
            std::printf("Device fault | EXT %s | vendor binary %s | NV checkpoints %s\n",
                        _api.query ? "on" : "off", _binary ? "on" : "off", _api.mark ? "on" : "off");
        }

        void beginFrame(uint32_t slot)
        {
            ++_frame;
            _slot = slot;
        }

        // Labels are string literals. Never dereference a marker returned by the driver.
        void mark(VkCommandBuffer cmd, const char* label)
        {
            const auto id = ++_serial;
            _history[id % _history.size()] = {id, _frame, label};
            if (_api.mark)
                _api.mark(cmd, reinterpret_cast<const void*>(id));
        }

        void submitted() { _submitted = _frame; }
        void presented() { _presented = _frame; }

        bool lost() const { return _lost; }

        void capture(VkResult result, std::string_view operation, std::string_view sample,
                     const VkPhysicalDeviceProperties& gpu, const Path& root)
        {
            if (result != VK_ERROR_DEVICE_LOST || _lost)
                return;
            _lost = true;
            std::fprintf(stderr, "VK_ERROR_DEVICE_LOST in %.*s | frame %llu | submitted %llu | presented %llu\n",
                         int(operation.size()), operation.data(), _frame, _submitted, _presented);
            if (root.empty())
                return;

            std::error_code ec;
            const auto stamp = std::chrono::system_clock::now().time_since_epoch();
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(stamp).count();
            const Path dir = root / std::format("fault-{}-{}", ms, _getpid());
            if (!std::filesystem::create_directories(dir, ec))
            {
                std::fprintf(stderr, "Cannot create device fault directory (%d)\n", ec.value());
                return;
            }

            const auto path = dir / "report.txt";
            std::ofstream out(path);
            if (!out)
            {
                std::fprintf(stderr, "Cannot open device fault report\n");
                return;
            }
            const auto& last = _history[_serial % _history.size()];
            out << "VK_ERROR_DEVICE_LOST in " << operation << "\nSample: " << sample
                << "\nUnix time (ms): " << ms << "\nGPU: " << gpu.deviceName
                << "\nVendor: 0x" << std::hex << gpu.vendorID << " device: 0x" << gpu.deviceID
                << " driver: 0x" << gpu.driverVersion << std::dec
                << "\nDevice API: " << VK_API_VERSION_MAJOR(gpu.apiVersion) << '.'
                << VK_API_VERSION_MINOR(gpu.apiVersion) << '.' << VK_API_VERSION_PATCH(gpu.apiVersion)
                << "\nCPU frame: " << _frame << " slot: " << _slot
                << "\nLast successful submit: " << _submitted
                << "\nLast accepted present: " << _presented
                << "\nLast CPU recording marker: " << (last.label ? last.label : "none") << " (frame " << last.frame << ")\n";
            out.flush();
            const auto utf8 = path.u8string();
            std::fprintf(stderr, "Device fault report: %s\n", reinterpret_cast<const char*>(utf8.c_str()));
            writeCheckpoints(out);
            out.flush();
            writeDetails(out, dir);
            out.close();
            if (!out)
                std::fprintf(stderr, "Device fault report write failed\n");
        }

      private:
        struct Marker
        {
            uintptr_t id{};
            uint64_t frame{};
            const char* label{};
        };

        void writeCheckpoints(std::ostream& out) const
        {
            out << "\nCPU recording history (not evidence of GPU completion)\n";
            const size_t count = (std::min)(_serial, _history.size());
            for (size_t i = 0; i < count; ++i)
            {
                const auto& item = _history[(_serial - count + i + 1) % _history.size()];
                out << '#' << item.id << " frame " << item.frame << ' ' << item.label << '\n';
            }

            if (!_api.checkpoints)
            {
                out << "NV checkpoints disabled or unavailable\n";
                return;
            }

            std::array<VkCheckpointDataNV, 64> points{};
            for (auto& point : points)
                point.sType = VK_STRUCTURE_TYPE_CHECKPOINT_DATA_NV;
            uint32_t size = uint32_t(points.size());
            _api.checkpoints(_queue, &size, points.data());
            out << "\nLast GPU checkpoints by graphics queue stage: " << size << '\n';
            for (uint32_t i = 0; i < size && i < points.size(); ++i)
            {
                const auto id = reinterpret_cast<uintptr_t>(points[i].pCheckpointMarker);
                const auto& item = _history[id % _history.size()];
                out << "stage 0x" << std::hex << points[i].stage << std::dec << " marker #" << id;
                if (id && item.id == id)
                    out << " frame " << item.frame << ' ' << item.label;
                else
                    out << " unknown or expired";
                out << '\n';
            }
        }

        static const char* addressType(VkDeviceFaultAddressTypeEXT type)
        {
            switch (type)
            {
            case VK_DEVICE_FAULT_ADDRESS_TYPE_NONE_EXT: return "none";
            case VK_DEVICE_FAULT_ADDRESS_TYPE_READ_INVALID_EXT: return "invalid read";
            case VK_DEVICE_FAULT_ADDRESS_TYPE_WRITE_INVALID_EXT: return "invalid write";
            case VK_DEVICE_FAULT_ADDRESS_TYPE_EXECUTE_INVALID_EXT: return "invalid execute";
            case VK_DEVICE_FAULT_ADDRESS_TYPE_INSTRUCTION_POINTER_UNKNOWN_EXT: return "unknown instruction pointer";
            case VK_DEVICE_FAULT_ADDRESS_TYPE_INSTRUCTION_POINTER_INVALID_EXT: return "invalid instruction pointer";
            case VK_DEVICE_FAULT_ADDRESS_TYPE_INSTRUCTION_POINTER_FAULT_EXT: return "faulting instruction pointer";
            default: return "unknown";
            }
        }

        template<size_t N> static std::string_view description(const char (&value)[N])
        {
            return {value, size_t(std::find(value, value + N, '\0') - value)};
        }

        void writeDetails(std::ostream& out, const Path& dir) const
        {
            if (!_api.query)
            {
                out << "VK_EXT_device_fault unavailable\n";
                return;
            }

            VkDeviceFaultCountsEXT counts{VK_STRUCTURE_TYPE_DEVICE_FAULT_COUNTS_EXT};
            const auto status = _api.query(_device, &counts, nullptr);
            if (status != VK_SUCCESS)
            {
                out << "vkGetDeviceFaultInfoEXT counts failed: " << int(status) << '\n';
                return;
            }

            const auto requested = counts;
            out << "\nDriver reports " << requested.addressInfoCount << " addresses, "
                << requested.vendorInfoCount << " vendor records, " << requested.vendorBinarySize
                << " vendor bytes\n";
            out.flush();

            // Bound allocations on the error path. Still collect text if the binary is too large.
            const uint32_t na = (std::min)(counts.addressInfoCount, 1024u);
            const uint32_t nv = (std::min)(counts.vendorInfoCount, 256u);
            const size_t nb = _binary && counts.vendorBinarySize <= (64u << 20) ? size_t(counts.vendorBinarySize) : 0;
            std::unique_ptr<VkDeviceFaultAddressInfoEXT[]> addresses(
                na ? new (std::nothrow) VkDeviceFaultAddressInfoEXT[na]{} : nullptr);
            std::unique_ptr<VkDeviceFaultVendorInfoEXT[]> vendors(
                nv ? new (std::nothrow) VkDeviceFaultVendorInfoEXT[nv]{} : nullptr);
            std::unique_ptr<char[]> binary(nb ? new (std::nothrow) char[nb] : nullptr);
            counts.addressInfoCount = addresses ? na : 0;
            counts.vendorInfoCount = vendors ? nv : 0;
            counts.vendorBinarySize = binary ? nb : 0;
            VkDeviceFaultInfoEXT info{VK_STRUCTURE_TYPE_DEVICE_FAULT_INFO_EXT};
            info.pAddressInfos = addresses.get();
            info.pVendorInfos = vendors.get();
            info.pVendorBinaryData = binary.get();
            const auto result = _api.query(_device, &counts, &info);
            if (result != VK_SUCCESS && result != VK_INCOMPLETE)
            {
                out << "vkGetDeviceFaultInfoEXT details failed: " << int(result) << '\n';
                return;
            }
            if (result == VK_INCOMPLETE)
                out << "VK_INCOMPLETE (partial report)\n";
            out << "Description: " << description(info.description) << '\n';
            for (uint32_t i = 0; addresses && i < na && i < counts.addressInfoCount; ++i)
            {
                const auto& a = addresses[i];
                out << addressType(a.addressType) << " GPU VA 0x" << std::hex << a.reportedAddress
                    << std::dec << " precision " << a.addressPrecision << " bytes\n";
            }
            for (uint32_t i = 0; vendors && i < nv && i < counts.vendorInfoCount; ++i)
            {
                const auto& v = vendors[i];
                out << description(v.description) << " code 0x" << std::hex << v.vendorFaultCode
                    << " data 0x" << v.vendorFaultData << std::dec << '\n';
            }

            if (!requested.vendorBinarySize)
                return;
            if (!binary || result != VK_SUCCESS || counts.vendorBinarySize != requested.vendorBinarySize)
            {
                out << "Vendor binary omitted (size limit, unavailable or incomplete)\n";
                return;
            }
            std::ofstream dump(dir / "vendor.bin", std::ios::binary);
            dump.write(binary.get(), nb);
            dump.close();
            if (!dump)
            {
                std::error_code ec;
                std::filesystem::remove(dir / "vendor.bin", ec);
                out << "Vendor binary write failed\n";
                return;
            }
            out << "Vendor binary: vendor.bin\n";
        }

        VkDevice _device{};
        VkQueue _queue{};
        Functions _api{};
        bool _binary{}, _lost{};
        uint32_t _slot{};
        uint64_t _frame{}, _submitted{}, _presented{};
        uintptr_t _serial{};
        std::array<Marker, 128> _history{};
    };
} // namespace Eugenix::Vulkan
