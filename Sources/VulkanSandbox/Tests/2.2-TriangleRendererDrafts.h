#pragma once

#include <fstream>


#include "LegacySampleApp.h"
#include "Render/Vertex.h"
#include "Render/Vulkan/Pipeline.h"

namespace
{
	// TODO : не лучший метод выюбора конфигов 
	// возможно перенести указание конфига в Main и передавать его в конструктор класса приложени€
	static Eugenix::Vulkan::AppConfig CreateDraftTriangleConfig()
	{
		Eugenix::Vulkan::AppConfig cfg;
		cfg.vulkan.apiVersion = VK_API_VERSION_1_3;
		cfg.vulkan.enableDynamicRendering = VK_TRUE;
		return cfg;
	}

	class Renderer
	{
	};
}

namespace Eugenix::Vulkan
{
	// TODO : предусмотреть как старт с версией 1.3, так и на версии 1.0 с проверкой наличи€ расширени€, с прокидываний всех нужных зависимостей в instance
	class TriangleRendererApp final : public LegacySampleApp
	{
	public:
		TriangleRendererApp() : LegacySampleApp(CreateDraftTriangleConfig())
		{
		}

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
