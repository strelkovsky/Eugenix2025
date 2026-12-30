#pragma once

#include "../DrawTrace.h"
#include "Render/Vulkan/DynamicUniformBuffer.h"
#include "Render/Vulkan/Texture.h"
#include <array>
#include <span>
#include <string>

namespace Eugenix::Vulkan::Tutorial
{
    struct Mesh;

    // The caller publishes all writes via image transitions or the compiled buffer plan.
    enum class ComputeSync { Global, ImageTransition, SampleNextMip, BufferGraph, IndirectInstances };

    struct StorageRange
    {
        VkDeviceSize offset, bytes;
        DrawTrace::Access access;
    };

    // Borrowed only for command recording. Start with a fresh packet for each pass.
    struct Inputs
    {
        Buffer* vertices{};
        Buffer* instances{};
        Buffer* extra{};
        Buffer* auxiliary{};
        Buffer* camera{};
        uint32_t compareMask{};
        uint32_t materialMask{}; // Material maps eligible for filtering, excluding depth and lighting inputs.
        std::array<Texture*, 6> textures{};
        Texture* cube{};
        Texture* output{};
        uint32_t outputLevel{};
        std::array<Texture*, 4> table{};
        Texture* localDepth{}; // glTF receiver, set 0 binding 15
        std::array<Texture*, 2> groundMaps{}; // Splat and detail, bindings 16 and 17
        DynamicUniformSlice constants{};
        // Optional single-level view for the first sampled image (binding 5).
        uint32_t inputMip = VK_REMAINING_MIP_LEVELS;
        // Descriptor type alone cannot distinguish readonly from writeonly storage buffers.
        std::array<DrawTrace::Access, 4> storageAccess{};
        ComputeSync sync = ComputeSync::Global;
        // Optional per-range inspector metadata for one storage binding. The views
        // describe shader accesses, not a change to the descriptor itself.
        uint32_t rangeBinding{};
        std::span<const StorageRange> storageRanges{};

        const Mesh* mesh{};

        // Same receiver slot in direct, bindless and mesh shader variants.
        void bindSurfaceTable(Buffer* materials, Texture* shadow)
        {
            vertices = materials;
            textures[4] = shadow;
        }

        void bindEnvironment(Texture* brdf, Texture* diffuse, Texture* specular,
                             Texture* firstProbe, Texture* secondProbe)
        {
            textures[5] = brdf;
            table = {diffuse, specular, firstProbe, secondProbe};
        }

        void bindCaster(Texture* albedo, bool filterMaterial = false)
        {
            textures[0] = albedo;
            materialMask = filterMaterial ? 1u : 0u;
        }

        // Indices in DescriptorKey::images, starting at set 0 binding 5.
        Texture* image(uint32_t index) const
        {
            if (index < textures.size())
                return textures[index];
            if (index == 6)
                return cube;
            if (index == 7)
                return output;
            if (index == 12)
                return localDepth;
            if (index >= 13)
                return groundMaps[index - 13];
            return table[index - 8];
        }

        uint32_t mip(uint32_t index) const
        {
            if (index == 0)
                return inputMip;
            if (index == 7 && output && output->levels > 1)
                return outputLevel;
            return VK_REMAINING_MIP_LEVELS;
        }
    };

    // Display effects pass semantic outputs forward. Only presentation needs all of them at once.
    struct DisplayInputs
    {
        Texture* color{};
        Texture* taaDepth{};
        Texture* clouds{};
        Texture* sky{};
        Buffer* exposure{};
        Texture* bloom{};
        Texture* bloomDetail{};
        Texture* lens{};
        Texture* gradeLut{};
        DynamicUniformSlice effects{};

        // Focus and motion blur already composite the sky into the resolved color.
        void resolveSky(Texture* resolved)
        {
            color = resolved;
            sky = clouds = nullptr;
        }

        Inputs inputs() const
        {
            Inputs result{.instances = exposure, .textures = {color, taaDepth, clouds, bloom, bloomDetail, lens},
                          .cube = sky, .constants = effects};
            result.table.fill(gradeLut);
            if (exposure)
                result.storageAccess[1] = DrawTrace::Access::Input;
            return result;
        }

        std::string shader() const
        {
            std::string name = sky ? "BistroSceneIBL" : "BistroScenePresent";
            if (taaDepth)
                name += "TAA";
            if (exposure)
                name += "Auto";
            if (bloom)
                name += "Glow";
            if (gradeLut)
                name += "Graded";
            return name + ".frag";
        }
    };

    // Common layout for the glTF and Bistro temporal reflection kernels.
    struct ReflectionHistory
    {
        Texture* response;
        Texture* normals;
        Texture* receiver;
        Texture* depth;
        Texture* trace;
        Texture* previous;
        Texture* motion{};
        Texture* output{};

        Inputs inputs() const
        {
            return {.textures = {response, normals, receiver, depth, trace, previous},
                    .cube = motion, .output = output, .sync = ComputeSync::ImageTransition};
        }
    };
}
