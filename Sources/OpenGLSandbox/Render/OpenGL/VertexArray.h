#pragma once

#include <span>

#include "SandboxCompileConfig.h"

#include "Object.h"
#include "StateCache.h"
#include "Render/Attribute.h"
#include "Buffer.h"

namespace
{
	constexpr bool use_integer_format(Eugenix::Render::DataType type)
	{
		switch (type)
		{
		case Eugenix::Render::DataType::Int:
		case Eugenix::Render::DataType::UInt:
			return true;
		default:
			return false;
		}
	}
}

namespace Eugenix
{
	namespace Render::OpenGL
	{
		class VertexArray final : public Object
		{
		public:
			void Create() override
			{
				glCreateVertexArrays(1, &_handle);
			}

			void Destroy() override
			{
				glDeleteVertexArrays(1, &_handle);
			_handle = 0;
			}

			void AttachVertices(uint32_t bindigSlot, const Buffer& buffer, GLint stride)
			{
				assert(buffer.NativeHandle() > 0);
				glVertexArrayVertexBuffer(_handle, bindigSlot, buffer.NativeHandle(), 0, stride);
			}

			void AttachIndices(const Buffer& buffer)
			{
				assert(buffer.NativeHandle() > 0);
				glVertexArrayElementBuffer(_handle, buffer.NativeHandle());
			}

			void BindingDivisor(uint32_t bindingSlot, uint32_t divisor)
			{
				glVertexArrayBindingDivisor(_handle, bindingSlot, divisor);
			}

			void Attribute(const Attribute& attribute)
			{
				if (use_integer_format(attribute.type))
				{
					glVertexArrayAttribIFormat(
						_handle,
						attribute.index,
						attribute.size,
						to_opengl_type(attribute.type),
						attribute.offset);
				}
				else
				{
					glVertexArrayAttribFormat(
						_handle,
						attribute.index,
						attribute.size,
						to_opengl_type(attribute.type),
						attribute.normalized ? GL_TRUE : GL_FALSE,
						attribute.offset);
				}

				glVertexArrayAttribBinding(_handle, attribute.index, attribute.binding);
				glEnableVertexArrayAttrib(_handle, attribute.index);
			}

			void Bind(StateCache* cache = nullptr)
			{
				if (!cache || cache->vao.Update(_handle, cache->stats.enabled, cache->stats.vertex))
					glBindVertexArray(_handle);
			}
		};
	} // namespace Render::OpenGL
} // namespace Eugenix
