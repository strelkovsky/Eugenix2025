#pragma once

#include <cassert>

#include "SandboxCompileConfig.h"

#include "Render/Types.h"

namespace Eugenix::Render::OpenGL
{
	constexpr GLenum to_opengl_type(DataType type)
	{
		switch (type)
		{
		case DataType::UByte : return GL_UNSIGNED_BYTE;
		case DataType::UInt : return GL_UNSIGNED_INT;
		case DataType::Int : return GL_INT;
		case DataType::Float : return GL_FLOAT;
		}
		assert(false && "Invalid DataType");
		return 0;
	}

	constexpr DataType to_native_type(GLenum type)
	{
		switch (type)
		{
		case GL_UNSIGNED_BYTE:
			return DataType::UByte;
		case GL_UNSIGNED_INT: 
		case GL_UNSIGNED_INT_VEC2:
		case GL_UNSIGNED_INT_VEC3:
		case GL_UNSIGNED_INT_VEC4:
			return DataType::UInt;
		case GL_FLOAT: 
		case GL_FLOAT_VEC2: 
		case GL_FLOAT_VEC3 : 
		case GL_FLOAT_VEC4 : 
			return DataType::Float;
		}
		assert(false && "Invalid GLSL attribute type");
	}

	constexpr GLenum to_opengl_type(PrimitiveType type)
	{
		switch (type)
		{
		case PrimitiveType::Triangles : return GL_TRIANGLES;
		case PrimitiveType::TrianglesAdjacency : return GL_TRIANGLES_ADJACENCY;
		case PrimitiveType::Patches : return GL_PATCHES;
		case PrimitiveType::Lines : return GL_LINES;
		}
		assert(false && "Invalid PrimitiveType");
		return 0;
	}

	constexpr GLenum to_opengl_type(ShaderStageType usage)
	{
		switch (usage)
		{
		case ShaderStageType::Vertex : return GL_VERTEX_SHADER;
		case ShaderStageType::Fragment : return GL_FRAGMENT_SHADER;
		case ShaderStageType::Geometry : return GL_GEOMETRY_SHADER;
		case ShaderStageType::TessellationControl : return GL_TESS_CONTROL_SHADER;
		case ShaderStageType::TessellationEvaluation : return GL_TESS_EVALUATION_SHADER;
		case ShaderStageType::Compute : return GL_COMPUTE_SHADER;
		}
		assert(false && "Invalid ShaderStageType");
		return 0;
	}

	constexpr GLenum to_opengl_type(BufferTarget target)
	{
		switch (target)
		{
		case BufferTarget::UBO: return GL_UNIFORM_BUFFER;
		}
		assert(false && "Invalid BufferTarget");
		return 0;
	}

	constexpr GLenum to_opengl_type(TextureParam param)
	{
		switch (param)
		{
		case TextureParam::WrapS: return GL_TEXTURE_WRAP_S;
		case TextureParam::WrapT: return GL_TEXTURE_WRAP_T;
		case TextureParam::WrapR: return GL_TEXTURE_WRAP_R;
		case TextureParam::MinFilter: return GL_TEXTURE_MIN_FILTER;
		case TextureParam::MagFilter: return GL_TEXTURE_MAG_FILTER;
		}
		assert(false && "Invalid TextureParam");
		return 0;
	}

	constexpr GLenum to_opengl_type(TextureWrapping wrapping)
	{
		switch (wrapping)
		{
		case TextureWrapping::Repeat: return GL_REPEAT;
		case TextureWrapping::MirroredRepeat: return GL_MIRRORED_REPEAT;
		case TextureWrapping::ClampToBorder: return GL_CLAMP_TO_BORDER;
		case TextureWrapping::ClampToEdge: return GL_CLAMP_TO_EDGE;
		}
		assert(false && "Invalid TextureWrapping");
		return 0;
	}

	constexpr GLenum to_opengl_type(TextureFilter filter)
	{
		switch (filter)
		{
		case TextureFilter::Linear: return GL_LINEAR;
		case TextureFilter::MipMapLinear: return GL_LINEAR_MIPMAP_LINEAR;
		case TextureFilter::Nearest: return GL_NEAREST;
		}
		assert(false && "Invalid TextureFilter");
		return 0;
	}

	constexpr GLenum to_opengl_type(PipelineFeature feature)
	{
		switch (feature)
		{
		case PipelineFeature::DepthTest:         return GL_DEPTH_TEST;
		case PipelineFeature::CullFace:          return GL_CULL_FACE;
		case PipelineFeature::Blend:             return GL_BLEND;
		case PipelineFeature::ScissorTest:       return GL_SCISSOR_TEST;
		case PipelineFeature::Multisample:       return GL_MULTISAMPLE;
		case PipelineFeature::StencilTest:       return GL_STENCIL_TEST;
		case PipelineFeature::PolygonOffsetFill: return GL_POLYGON_OFFSET_FILL;
		}

		assert(false && "Invalid PipelineFeature");
		return 0;
	}

	constexpr GLbitfield to_opengl_type(ClearFlags combined)
	{
		GLbitfield result = 0;
		const auto bits = static_cast<unsigned>(combined);

		if ((bits & static_cast<unsigned>(ClearFlags::Color)) != 0)
			result |= GL_COLOR_BUFFER_BIT;

		if ((bits & static_cast<unsigned>(ClearFlags::Depth)) != 0)
			result |= GL_DEPTH_BUFFER_BIT;

		if ((bits & static_cast<unsigned>(ClearFlags::Stencil)) != 0)
			result |= GL_STENCIL_BUFFER_BIT;

		return result;
	}
} // namespace Eugenix::Render::OpenGL
