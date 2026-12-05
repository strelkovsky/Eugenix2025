#pragma once

#include "SandboxCompileConfig.h"
#include <stdexcept>

#include "Object.h"
#include "OpenGLTypes.h"

#include "Core/Data.h"

// TODO : remove
#include "../../Tests/TestUtils.h"

namespace Eugenix::Render::OpenGL
{
	class Buffer final : public Object
	{
	public:
		void Create() override
		{
			glCreateBuffers(1, &_handle);
		}

		void Destroy() override
		{
			glDeleteBuffers(1, &_handle);
			_handle = 0;
			_size = 0;
		}

		void Storage(const Core::Data& data, uint32_t flag = 0)
		{
			if (data.size == 0) throw std::invalid_argument("Buffer storage size must be positive");
			_size = data.size;
			glNamedBufferStorage(_handle, data.size, data.ptr, flag);
		}

		void Update(const Core::Data& data, uint32_t offset = 0)
		{
			if (!data.ptr || data.size == 0 || offset > _size || data.size > _size - offset)
				throw std::out_of_range("Buffer update exceeds allocated storage");
			glNamedBufferSubData(_handle, offset, data.size, data.ptr);
		}

		void Bind(BufferTarget target, BufferBinding binding)
		{
			glBindBufferBase(to_opengl_type(target), (GLuint)binding, _handle);
		}
	private:
		size_t _size{};
	};
} // namespace Eugenix::Render::OpenGL
