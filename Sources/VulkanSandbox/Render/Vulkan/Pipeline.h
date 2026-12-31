#pragma once

#include "ResourceEvents.h"
#include "ShaderModule.h"
#include "Result.h"
#include <array>
#include <compare>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace Eugenix::Vulkan
{
    class DebugUtils;
    class GpuLifetime;
    class PipelineCache;
    struct VulkanDeviceInfo;

    // The sample compiler resolves generated variants and tracks dependencies.
    struct ShaderSource
    {
        virtual const std::filesystem::path& directory() const = 0;
        virtual std::filesystem::path shaderPath(const std::string& stage, const std::filesystem::path& directory) = 0;

      protected:
        ~ShaderSource() = default;
    };

    namespace Pipelines
    {
        struct Layout;

        enum class Blend
        {
            Opaque,
            Alpha,
            AlphaAdd,
            Add,
            Weighted,
            Premultiplied
        };
        enum class Stencil
        {
            None,
            Mark,
            Outline,
            Volume,
            Inside
        };

        struct VertexLayout
        {
            struct Attribute
            {
                uint32_t location, components, offset, binding;
                VkFormat format = VK_FORMAT_UNDEFINED;
                auto operator<=>(const Attribute&) const = default;
            };
            std::array<uint32_t, 4> strides{};
            std::array<bool, 4> instanced{};
            std::vector<Attribute> attributes;
            auto operator<=>(const VertexLayout&) const = default;
        };

        struct Program
        {
            std::string vertex = "mesh.vert", fragment = "lit.frag", geometry, patch;
            VkPrimitiveTopology topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
            Blend blend{};
            Stencil stencil{};
            VkCullModeFlags cull{};
            bool depthWrite = true, wire = false;
            std::array<VkFormat, ResourceEvents::maxColors> formats{};
            VkFormat depth{};
            VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
            VertexLayout vertexLayout;
            bool useDepth = true, clockwise = false;
            VkCompareOp compare = VK_COMPARE_OP_LESS;
            uint32_t patchVertices = 3;
            float lineWidth = 1;
            bool bias{};
            bool usesTextureTable{};
            bool meshShader{};
            std::string task;
            // Part of the pipeline key, including when rebuilding a shader after F5.
            uint32_t meshGroupSize{}, taskGroupSize{}, taskEntryWords{2};

            VkPrimitiveTopology inputTopology() const
            {
                return patch.empty() ? topology : VK_PRIMITIVE_TOPOLOGY_PATCH_LIST;
            }

            auto operator<=>(const Program&) const = default;
        };

        bool affected(const Program& program, const std::set<std::string>& changed);

        // These bindings stay valid until clear() or discardCompute(), including during reload.
        struct Target
        {
            VkPipelineLayout layout{};
            VkRenderPass renderPass{};
            const Layout* extra{};
            const VkShaderDescriptorSetAndBindingMappingInfoEXT* mapping{};

            auto operator<=>(const Target&) const = default;
        };
    }

    class PipelineLibrary
    {
      public:
        PipelineLibrary(const VulkanDeviceInfo& vk, PipelineCache& cache, const DebugUtils& debug, ShaderSource& source);
        PipelineLibrary(const PipelineLibrary&) = delete;
        PipelineLibrary& operator=(const PipelineLibrary&) = delete;
        ~PipelineLibrary();

        // A graphics slot remains stable across reloads. Read its current handle when recording.
        Result<const VkPipeline*> graphics(Pipelines::Program program, Pipelines::Target target);
        Result<VkPipeline> compute(const std::string& name, Pipelines::Target target);
        Result<size_t> reload(const std::filesystem::path& directory, const std::set<std::string>& changed,
                              GpuLifetime& lifetime);
        size_t shaderCount() const { return _shaders.size(); }
        void discardCompute(const std::string& name, GpuLifetime& lifetime);
        void clear();

      private:
        using GraphicsKey = std::pair<Pipelines::Program, Pipelines::Target>;
        using ComputeKey = std::pair<std::string, Pipelines::Target>;

        Result<VkPipeline> createGraphics(const GraphicsKey& key, const std::filesystem::path& directory,
                                           ShaderLibrary& shaders);
        Result<VkPipeline> createCompute(const ComputeKey& key, const std::filesystem::path& directory,
                                           ShaderLibrary& shaders);

        const VulkanDeviceInfo& _vk;
        PipelineCache& _cache;
        const DebugUtils& _debug;
        ShaderSource& _source;
        ShaderLibrary _shaders;
        std::map<GraphicsKey, VkPipeline> _graphics;
        std::map<ComputeKey, VkPipeline> _compute;
    };

    Result<VkPipelineLayout> CreatePipelineLayout(
        VkDevice device, const VkAllocationCallbacks* allocator,
        const std::vector<VkDescriptorSetLayout>& setLayouts = {},
        const std::vector<VkPushConstantRange>& pushConstants = {});
} // namespace Eugenix::Vulkan
