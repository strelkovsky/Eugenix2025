#pragma once

namespace Eugenix
{
	namespace Render
	{
		enum struct MemoryProperty
		{

		};

		enum struct BufferUsage
		{

		};

		enum struct ImageFormat
		{
			RGBA8_UNORM, // VK_FORMAT_R8G8B8A8_UNORM
			RGBA8_SRGB // VK_FORMAT_R8G8B8A8_SRGB
		};

		enum struct ImageType
		{
			Image2D
		};

		enum struct IndexType
		{
			UINT_32 // GL_UNSIGNED_INT & VK_INDEX_TYPE_UINT32
		};

		enum struct AddressMode
		{
			Wrap,
			Clamp,
			Mirror,
			Border
		};

		enum struct CullMode
		{
			None,
			CW,
			CCW
		};
	} // namespace Render
} // namespace Eugenix
