#pragma once

#include "SandboxCompileConfig.h"

#include "OpenGLTypes.h"

// TODO : move to Render Core
namespace Eugenix::Render::OpenGL::Commands
{
	inline void PatchVertices(uint32_t count)
	{
		glPatchParameteri(GL_PATCH_VERTICES, static_cast<GLint>(count));
	}

	inline void Clear(float r, float g, float b)
	{
		glClearColor(r, g, b, 1.0f);
	}

	inline void Clear(ClearFlags mask)
	{
		glClear(to_opengl_type(mask));
	}

	inline void Viewport(uint32_t x, uint32_t y, uint32_t width, uint32_t height)
	{
		glViewport(x, y, width, height);
	}

	inline void DepthMask(bool enable)
	{
		glDepthMask(enable ? GL_TRUE : GL_FALSE);
	}

	inline void DrawVertices(PrimitiveType primitiveType, uint32_t verticesCount, uint32_t first = 0)
	{
		glDrawArrays(to_opengl_type(primitiveType), first, verticesCount);
	}

	inline void DrawIndexed(PrimitiveType primitiveType, uint32_t indicesCount, DataType indexType)
	{
		glDrawElements(to_opengl_type(primitiveType), indicesCount, to_opengl_type(indexType), nullptr);
	}

	inline void DrawIndexedInstanced(PrimitiveType primitiveType, uint32_t indicesCount,
		DataType indexType, uint32_t instanceCount, uint32_t firstInstance = 0)
	{
		glDrawElementsInstancedBaseInstance(to_opengl_type(primitiveType), indicesCount,
			to_opengl_type(indexType), nullptr, static_cast<GLsizei>(instanceCount), firstInstance);
	}
} // Eugenix::Render::Opengl
