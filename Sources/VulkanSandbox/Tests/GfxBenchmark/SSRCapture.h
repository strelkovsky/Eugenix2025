#pragma once

#include "Render/Vulkan/Buffer.h"
#include "Render/Vulkan/Environment.h"
#include <filesystem>
#include <fstream>
#include <format>

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    // One sparse reference frame every 15 submissions. Reuse a single host buffer
    // only after the corresponding frame slot has completed.
    struct SSRCapture
    {
        static constexpr uint32_t capacity = 65536, stride = 36 * sizeof(float);
        static constexpr size_t bytes = 16 + capacity * stride;
        std::filesystem::path directory{environmentVariable(L"EUGENIX_BISTRO_SSR_DATA")};
        Buffer* records{};
        uint32_t pendingSlot = UINT32_MAX;
        unsigned frame{}, shot{};
        bool stochastic{};

        bool enabled() const { return !directory.empty(); }

        bool scheduled(unsigned submitted, unsigned warmup, unsigned samples) const
        {
            return enabled() && submitted >= warmup && submitted < warmup + samples &&
                   (submitted - warmup) % 15 == 7;
        }

        Result<> begin(uint32_t slot, unsigned index, unsigned view, bool ggx)
        {
            if (pendingSlot != UINT32_MAX)
                return fail(ErrorKind::InvalidState, "SSR capture still pending");
            const uint32_t zero = 0;
            EX_TRY(records->write(&zero, sizeof(zero)));
            pendingSlot = slot;
            frame = index;
            shot = view;
            stochastic = ggx;
            return {};
        }

        Result<> complete(uint32_t slot)
        {
            if (pendingSlot != slot)
                return {};
            pendingSlot = UINT32_MAX;
            std::span<uint32_t> data;
            EX_ASSIGN(data, records->mapped<uint32_t>());
            if (data.front() > capacity)
                return fail(ErrorKind::InvalidState, "SSR sample buffer overflow");

            std::error_code ec;
            std::filesystem::create_directories(directory, ec);
            if (ec)
                return fail(ErrorKind::Asset, "Cannot create SSR capture directory");
            const auto path = directory / std::format("{}shot{}-{:04}.ssr", stochastic ? "ggx-" : "", shot, frame);
            std::ofstream out(path, std::ios::binary | std::ios::noreplace);
            out.write(reinterpret_cast<const char*>(data.data() + 4), size_t(data.front()) * stride);
            out.close();
            if (!out)
                return fail(ErrorKind::Asset, "Cannot write SSR samples, use a fresh capture directory");
            std::printf("Bistro SSR capture | shot %u frame %u | %u records\n", shot, frame, data.front());
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro
