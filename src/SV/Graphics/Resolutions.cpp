#include "SV/Graphics/Resolutions.hpp"

#include <algorithm>
#include <cmath>

namespace SV
{
	namespace
	{
		constexpr uint32_t STANDARD_HEIGHTS[] = { 2160, 1800, 1600, 1440, 1200, 1080, 900, 720 };
		// (UTF-8 for ×)
		constexpr const char* TIMES = " \xC3\x97 ";
	}

	std::vector<Resolution> ResolutionsFor(const uint32_t nativeWidth, const uint32_t nativeHeight, const float contentScale,
	                                       const uint32_t maxWidth, const uint32_t maxHeight)
	{
		std::vector<Resolution> resolutions;
		if (nativeWidth == 0 || nativeHeight == 0)
			return resolutions;
		const double aspect = (double)nativeWidth / (double)nativeHeight;

		auto Add = [&](const uint32_t width, const uint32_t height, const char* suffix) {
			if (height == 0 || width == 0)
				return;
			for (const Resolution& resolution : resolutions)
				if (resolution.height == height)
					return;
			if ((maxWidth != 0 && width > maxWidth) || (maxHeight != 0 && height > maxHeight))
				return;
			std::string label = std::to_string(width) + TIMES + std::to_string(height);
			if (suffix != nullptr)
				label += suffix;
			resolutions.push_back({ width, height, std::move(label) });
		};
		// At the display's aspect ratio, an even number of pixels wide
		auto WidthFor = [aspect](const uint32_t height) {
			return (uint32_t)std::lround(0.5 * aspect * (double)height) * 2;
		};

		Add(nativeWidth, nativeHeight, " (native)");
		for (const uint32_t height : STANDARD_HEIGHTS)
			if (height < nativeHeight)
				Add(WidthFor(height), height, (" (" + std::to_string(height) + "p)").c_str());
		if (contentScale > 1.01f)
		{
			const uint32_t height = (uint32_t)std::lround((double)nativeHeight / (double)contentScale);
			Add(WidthFor(height), height, nullptr);
		}

		std::sort(resolutions.begin(), resolutions.end(),
		          [](const Resolution& a, const Resolution& b) { return a.height > b.height; });
		return resolutions;
	}
}
