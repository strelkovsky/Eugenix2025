#pragma once

#include "Result.h"
#include <cstddef>
#include <span>

namespace Eugenix::Vulkan
{
    class Buffer;
    class Texture;

    // Borrows the current command buffer. The caller owns layouts, pass boundaries and submission.
    class TransferEncoder
    {
      public:
        explicit TransferEncoder(VkCommandBuffer cmd) : _cmd(cmd) {}

        [[nodiscard]] Status copyBuffer(const Buffer& src, const Buffer& dst, VkBufferCopy region) const;
        [[nodiscard]] Status fill(const Buffer& dst, VkDeviceSize offset, VkDeviceSize bytes, uint32_t value) const;
        [[nodiscard]] Status update(const Buffer& dst, VkDeviceSize offset, std::span<const std::byte> data) const;
        [[nodiscard]] Status copyImage(const Texture& src, const Texture& dst,
                                       std::span<const VkImageCopy> regions) const;

        // Tightly packed staging data. The texture uploader validates the complete mip chain.
        void upload(VkBuffer src, VkImage dst, std::span<const VkBufferImageCopy> regions, VkDeviceSize bytes) const;
        void blit(VkImage src, VkImage dst, const VkImageBlit& region, VkFilter filter) const;
        void readImage(VkImage src, VkBuffer dst, const VkBufferImageCopy& region, VkDeviceSize bytes) const;

        struct BufferRead
        {
            const Buffer* source;
            VkBufferCopy region;
        };

        // Inspector snapshots share a host-visible destination and a single pair of barriers.
        [[nodiscard]] Status readBuffers(std::span<const BufferRead> reads, const Buffer& dst) const;
        void finishReadback() const;

      private:
        void recordCopy(VkBuffer src, VkBuffer dst, VkBufferCopy region) const;

        VkCommandBuffer _cmd;
    };
} // namespace Eugenix::Vulkan
