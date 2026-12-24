#pragma once

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <locale>
#include <vector>
#include "Render/Vulkan/Result.h"
#include "RenderStats.h"

namespace Eugenix::Vulkan::Benchmark
{
    struct Options
    {
        std::filesystem::path csv;
        unsigned warmup = 60;
    };

    // Present intervals and GPU results arrive at different times, both in submission order.
    class Recorder
    {
        using Clock = std::chrono::steady_clock;

        struct Row
        {
            double frameMs{}, cpuMs{};
            std::optional<double> gpuMs;
            uint32_t drawCalls{}, draws{}, dispatches{}, passes{};
            uint64_t triangles{}, instances{};
        };

      public:
        Recorder(const Options& options, unsigned total) : _options(options), _total(total),
            _rows(total - options.warmup) {}

        void presented()
        {
            const auto now = Clock::now();
            if (_presented >= _options.warmup)
                _rows[_presented - _options.warmup].frameMs =
                    std::chrono::duration<double, std::milli>(now - _previous).count();
            ++_presented;
            _previous = now;
        }

        void completed(const RenderStats& stats)
        {
            const unsigned index = _completed++;
            if (index < _options.warmup)
                return;
            auto& row = _rows[index - _options.warmup];
            row.cpuMs = stats.cpuMs;
            row.gpuMs = stats.gpuMs;
            row.drawCalls = stats.drawCalls;
            row.draws = stats.draws;
            row.triangles = stats.triangles;
            row.instances = stats.instances;
            row.dispatches = stats.dispatches;
            row.passes = stats.passes;
        }

        bool allPresented() const { return _presented == _total; }

        Result<> save(const VkPhysicalDeviceProperties& gpu, VkExtent2D extent, VkPresentModeKHR mode,
                      unsigned inFlight, bool validation) const
        {
            if (!allPresented() || _completed != _total)
                return fail(ErrorKind::InvalidState, "Incomplete benchmark run");

            std::error_code ec;
            std::filesystem::create_directories(_options.csv.parent_path(), ec);
            if (ec)
                return fail(ErrorKind::Asset, "Cannot create benchmark output directory");
            std::ofstream out(_options.csv, std::ios::noreplace);
            if (!out)
                return fail(ErrorKind::Asset, "Cannot create benchmark CSV (use a new filename)");

            // No formatting, file I/O or extra waits in the timed loop.
            out.imbue(std::locale::classic());
            out << "frame,frame_ms,cpu_ms,gpu_ms,draw_calls,draws,triangles,instances,dispatches,passes,"
                   "width,height,in_flight,present_mode,gpu,vendor_id,device_id,driver,build,validation\n";
#ifdef NDEBUG
            constexpr auto build = "Release";
#else
            constexpr auto build = "Debug";
#endif
            out << std::fixed << std::setprecision(6);
            unsigned number = _options.warmup;
            for (const auto& row : _rows)
            {
                out << number++ << ',' << row.frameMs << ',' << row.cpuMs << ',';
                if (row.gpuMs)
                    out << *row.gpuMs;
                out << ',' << row.drawCalls << ',' << row.draws << ',' << row.triangles << ',' << row.instances
                    << ',' << row.dispatches << ',' << row.passes << ',' << extent.width << ',' << extent.height
                    << ',' << inFlight << ',' << int(mode) << ',' << std::quoted(gpu.deviceName, '"', '"')
                    << ',' << gpu.vendorID << ',' << gpu.deviceID << ',' << gpu.driverVersion << ',' << build
                    << ',' << validation << '\n';
            }
            out.close();
            if (!out)
            {
                std::filesystem::remove(_options.csv, ec);
                return fail(ErrorKind::Asset, "Cannot write benchmark CSV");
            }
            std::printf("Benchmark | %u warmup | %zu measured | %ls\n", _options.warmup, _rows.size(),
                        _options.csv.c_str());
            return {};
        }

      private:
        Options _options;
        unsigned _total{}, _presented{}, _completed{};
        Clock::time_point _previous;
        std::vector<Row> _rows;
    };
} // namespace Eugenix::Vulkan::Benchmark
