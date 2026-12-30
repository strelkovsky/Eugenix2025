#pragma once

#include <fstream>


#include "LegacySampleApp.h"
#include "Render/Vertex.h"
#include "Render/Vulkan/Pipeline.h"

namespace Eugenix::Vulkan
{
	class TriangleApp final : public LegacySampleApp
	{
	protected:
		Status prepareSample() override
		{
			EX_TRY(createPipelineLayout());
			EX_ASSIGN(_vertexBuffer, uploadGeometry(Render::triangleVertices, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT));
			return {};
		}

	private:
		void recordDraws(VkCommandBuffer cmdBuffer) override
		{
			bindSamplePipeline(cmdBuffer);
			bindVertexBuffer(cmdBuffer, 0, _vertexBuffer, 0);
			issueDraw(cmdBuffer, static_cast<uint32_t>(Render::triangleVertices.size()), 1, 0, 0);
			_stats.draw(static_cast<uint32_t>(Render::triangleVertices.size()));
		}

		Status createPipelineLayout()
		{
			EX_ASSIGN(_pipelineLayout, CreatePipelineLayout(_vk.device, _vk.allocator));
			return {};
		}

		Status createPipeline() override
		{
			return createVertexPipeline<Render::Vertex>(
				"TriangleApp/main.vert", "TriangleApp/main.frag", VK_FRONT_FACE_CLOCKWISE);
		}

		VkBuffer _vertexBuffer{};
	};
} // namespace Eugenix::Vulkan
