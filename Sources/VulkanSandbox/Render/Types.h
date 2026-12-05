#pragma once

namespace Eugenix::Render
{
	enum struct ImageAspect
	{
		Color,
		Depth
	};

	enum struct Filter
	{
		Linear,
		Nearest
	};

	enum struct AddressMode
	{
		Repeat,
		ClampToEdge
	};
} // namespace Eugenix::Render
