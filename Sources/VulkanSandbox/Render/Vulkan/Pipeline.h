#pragma once

#include <array>
#include <filesystem>
#include <fstream>
#include "Result.h"

#include <glm/glm.hpp>

#include "Vulkan.h"

namespace
{
	inline VkPipelineShaderStageCreateInfo ShaderStageInfo(VkShaderModule module, VkShaderStageFlagBits stage, const char* entryPoint = "main")
	{
		VkPipelineShaderStageCreateInfo shaderStageInfo{ VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO };

		shaderStageInfo.stage = stage;
		shaderStageInfo.module = module;
		shaderStageInfo.pName = entryPoint;

		return shaderStageInfo;
	}
}

namespace Eugenix::Vulkan
{
	struct ShaderStageDesc
	{
		VkShaderModule module{ VK_NULL_HANDLE };
		VkShaderStageFlagBits stage{};
		const char* entryPoint{ "main" };
	};

	class ShaderModule
	{
	public:
		ShaderModule() = default;
		ShaderModule(const ShaderModule&) = delete;
		ShaderModule& operator=(const ShaderModule&) = delete;

		~ShaderModule()
		{
			if (_module)
				vkDestroyShaderModule(_device, _module, _allocator);
		}

		Result<> load(VkDevice device, const VkAllocationCallbacks* allocator, const std::filesystem::path& path)
		{
			if (_module)
				return fail(ErrorKind::InvalidState, "Shader module already loaded");
			std::ifstream file(path, std::ios::binary | std::ios::ate);
			if (!file)
				return fail(ErrorKind::Asset, "Missing SPIR-V: " + path.string());

			const std::streamoff bytes = file.tellg();
			if (bytes < 20 || bytes % sizeof(uint32_t))
				return fail(ErrorKind::Asset, "Invalid SPIR-V size: " + path.string());
			std::vector<uint32_t> words(size_t(bytes) / sizeof(uint32_t));
			file.seekg(0);
			if (!file.read(reinterpret_cast<char*>(words.data()), bytes) || words.front() != 0x07230203u)
				return fail(ErrorKind::Asset, "Invalid SPIR-V: " + path.string());

			VkShaderModuleCreateInfo info{ VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
			info.codeSize = size_t(bytes);
			info.pCode = words.data();
			VkShaderModule module{};
			EX_TRY(checkResult(vkCreateShaderModule(device, &info, allocator, &module), "vkCreateShaderModule"));
			_device = device;
			_allocator = allocator;
			_module = module;
			return {};
		}

		VkShaderModule Get() const { return _module; }

	private:
		VkDevice _device{};
		const VkAllocationCallbacks* _allocator{};
		VkShaderModule _module{};
	};

	[[nodiscard]] inline Result<VkPipelineLayout> CreatePipelineLayout(
		VkDevice device,
		const VkAllocationCallbacks* allocator,
		const std::vector<VkDescriptorSetLayout> setLayouts = {},
		const std::vector<VkPushConstantRange> pushConstants = {})
	{
		const auto pipelineLayoutInfo = VkPipelineLayoutCreateInfo
		{
			.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
			.pNext = nullptr,
			.flags = 0,
			.setLayoutCount = static_cast<uint32_t>(setLayouts.size()),
			.pSetLayouts = setLayouts.data(),
			// VkPushConstantRange - самый быстрый способ передачи данных из кода в шейдер
			.pushConstantRangeCount = static_cast<uint32_t>(pushConstants.size()),
			.pPushConstantRanges = pushConstants.data()
		};

		VkPipelineLayout pipelineLayout{};
		EX_TRY(checkResult(vkCreatePipelineLayout(device, &pipelineLayoutInfo, allocator, &pipelineLayout), "vkCreatePipelineLayout"));

		return pipelineLayout;
	}

	[[nodiscard]] inline Result<VkPipeline> CreatePipeline(
		VkDevice device,
		const VkAllocationCallbacks* allocator,
		std::vector<ShaderStageDesc> shaderStageDescs,
		// TODO : лучше передавать тип вершины может?
		const std::vector<VkVertexInputBindingDescription>& bindings,
		// TODO : лучше передавать тип вершины может?
		const std::vector<VkVertexInputAttributeDescription>& attributes,
		VkFrontFace frontFace, // TODO : разобраться, почему разные frontFace в примерах треугольника и UBO. Посмотреть оригинал.
		VkPipelineLayout layout,
		VkRenderPass renderPass,
		VkPipelineRenderingCreateInfo renderingInfo = {})
	{
		// STAGES
		std::vector<VkPipelineShaderStageCreateInfo> shaderStages;
		shaderStages.reserve(shaderStageDescs.size());
		for (const auto& s : shaderStageDescs)
		{
			shaderStages.push_back(ShaderStageInfo(s.module, s.stage, s.entryPoint));
		}

		// VERTEX INPUT
		const auto vertexInput = VkPipelineVertexInputStateCreateInfo
		{
			.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
			.pNext = nullptr,
			.vertexBindingDescriptionCount = static_cast<uint32_t>(bindings.size()),
			.pVertexBindingDescriptions = bindings.data(),
			.vertexAttributeDescriptionCount = static_cast<uint32_t>(attributes.size()),
			.pVertexAttributeDescriptions = attributes.data()
		};

		// INPUT ASSEMBLY
		const auto inputAssembly = VkPipelineInputAssemblyStateCreateInfo
		{
			.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
			.pNext = nullptr,
			.flags = 0,
			.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
			.primitiveRestartEnable = VK_FALSE
		};

		// VIEWPORT
		// Use dynamic state (?)
		const auto viewportState = VkPipelineViewportStateCreateInfo
		{
			.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
			.pNext = nullptr,
			.flags = 0,
			.viewportCount = 1,
			.pViewports = nullptr,
			.scissorCount = 1,
			.pScissors = nullptr
		};

		const auto rasterizationState = VkPipelineRasterizationStateCreateInfo
		{
			.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
			.pNext = nullptr,
			.flags = 0,
			.depthClampEnable = VK_FALSE,
			.rasterizerDiscardEnable = VK_FALSE,
			.polygonMode = VK_POLYGON_MODE_FILL,
			.cullMode = VK_CULL_MODE_BACK_BIT,
			//.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE,
			//.frontFace = VK_FRONT_FACE_CLOCKWISE,
			.frontFace = frontFace,
			.depthBiasEnable = VK_FALSE,
			.depthBiasConstantFactor = 0.0f,
			.depthBiasClamp = 0.0f,
			.depthBiasSlopeFactor = 0.0f,
			.lineWidth = 1.0f
		};

		const auto multisampleState = VkPipelineMultisampleStateCreateInfo
		{
			.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
			.pNext = nullptr,
			.flags = 0,
			.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT,
			.sampleShadingEnable = VK_FALSE,
			.minSampleShading = 1.0f,
			.pSampleMask = nullptr,
			.alphaToCoverageEnable = VK_FALSE,
			.alphaToOneEnable = VK_FALSE
		};

		const auto depthStencilState = VkPipelineDepthStencilStateCreateInfo
		{
			.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
			.pNext = nullptr,
			.flags = 0,
			.depthTestEnable = VK_TRUE,
			.depthWriteEnable = VK_TRUE,
			.depthCompareOp = VK_COMPARE_OP_LESS,
			.depthBoundsTestEnable = VK_FALSE,
			.stencilTestEnable = VK_FALSE,
			.front = {},
			.back = {},
			.minDepthBounds = 0.0f, 
			.maxDepthBounds = 1.0f
		};

		std::vector<VkPipelineColorBlendAttachmentState> attachments(1);
		attachments[0].blendEnable = VK_FALSE;
		attachments[0].srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
		attachments[0].dstColorBlendFactor = VK_BLEND_FACTOR_ZERO;
		attachments[0].colorBlendOp = VK_BLEND_OP_ADD;
		attachments[0].srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
		attachments[0].dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
		attachments[0].alphaBlendOp = VK_BLEND_OP_ADD;
		attachments[0].colorWriteMask = VK_COLOR_COMPONENT_R_BIT |
										VK_COLOR_COMPONENT_G_BIT |
										VK_COLOR_COMPONENT_B_BIT |
										VK_COLOR_COMPONENT_A_BIT;

		const auto colorBlendState = VkPipelineColorBlendStateCreateInfo
		{
			.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
			.pNext = nullptr,
			.flags = 0,
			.logicOpEnable = VK_FALSE,
			.logicOp = VK_LOGIC_OP_COPY,
			.attachmentCount = static_cast<uint32_t>(attachments.size()),
			.pAttachments = attachments.data()
		};

		std::vector<VkDynamicState> dynamicStates =
		{
			VK_DYNAMIC_STATE_VIEWPORT,
			VK_DYNAMIC_STATE_SCISSOR
		};

		const auto dynamicState = VkPipelineDynamicStateCreateInfo
		{
			.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
			.pNext = nullptr,
			.flags = 0,
			.dynamicStateCount = static_cast<uint32_t>(dynamicStates.size()),
			.pDynamicStates = dynamicStates.data()
		};

		const auto pipelineInfo = VkGraphicsPipelineCreateInfo
		{
			.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
			.pNext = (renderPass != VK_NULL_HANDLE) ? nullptr : &renderingInfo,
			.flags = 0,

			.stageCount = static_cast<uint32_t>(shaderStages.size()),
			.pStages = shaderStages.data(),

			.pVertexInputState = &vertexInput,
			.pInputAssemblyState = &inputAssembly,
			.pTessellationState = nullptr,
			.pViewportState = &viewportState,
			.pRasterizationState = &rasterizationState,
			.pMultisampleState = &multisampleState,
			.pDepthStencilState = &depthStencilState,
			.pColorBlendState = &colorBlendState,
			.pDynamicState = &dynamicState,

			.layout = layout,
			.renderPass = renderPass,
			.subpass = 0,
			.basePipelineHandle = nullptr,
			.basePipelineIndex = 0
		};

		VkPipeline pipeline{};
		EX_TRY(checkResult(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &pipelineInfo, allocator, &pipeline), "vkCreateGraphicsPipelines"));

		return pipeline;
	}
} // namespace Eugenix::Vulkan
