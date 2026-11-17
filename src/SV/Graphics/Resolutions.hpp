#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace SV
{
	// A resolution to offer for a display
	struct Resolution
	{
		uint32_t width = 0, height = 0;
		std::string label; // "1728 × 1080 (1080p)"
	};

	// The resolutions to offer for a display `nativeWidth` by `nativeHeight` pixels at
	// `contentScale` pixels a point, tallest first: its own, its size in points (on a high density
	// display) and the usual heights below it (2160, 1800, 1600, 1440, 1200, 1080, 900 and 720
	// lines), each at the display's aspect ratio (widths rounded to even). Those wider or taller
	// than `maxWidth` by `maxHeight` are left out (0 for no limit).
	std::vector<Resolution> ResolutionsFor(uint32_t nativeWidth, uint32_t nativeHeight, float contentScale,
	                                       uint32_t maxWidth = 0, uint32_t maxHeight = 0);
}
