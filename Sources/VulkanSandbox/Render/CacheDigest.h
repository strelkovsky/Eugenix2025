#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace Eugenix::Vulkan
{
    // Word-wise checksum for detecting stale inputs and accidental file corruption.
    inline uint64_t cacheDigest(const void* data, size_t bytes, uint64_t hash = 14695981039346656037ull)
    {
        const auto* p = static_cast<const uint8_t*>(data);
        constexpr uint64_t prime = 1099511628211ull;
        while (bytes >= 8)
        {
            uint64_t word;
            std::memcpy(&word, p, sizeof(word));
            hash = (hash ^ word) * prime;
            p += 8;
            bytes -= 8;
        }
        for (size_t i = 0; i < bytes; ++i)
            hash = (hash ^ p[i]) * prime;
        return hash;
    }
} // namespace Eugenix::Vulkan
