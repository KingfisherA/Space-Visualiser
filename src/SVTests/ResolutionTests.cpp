#include <cmath>

#include "SV/Graphics/DisplaySettings.hpp"
#include "SV/Graphics/Resolutions.hpp"
#include "Test.hpp"

using namespace SV;

namespace
{
	const Resolution* WithHeight(const std::vector<Resolution>& resolutions, const uint32_t height)
	{
		for (const Resolution& resolution : resolutions)
			if (resolution.height == height)
				return &resolution;
		return nullptr;
	}
}

TEST(ResolutionsOfARetinaDisplay)
{
	const std::vector<Resolution> resolutions = ResolutionsFor(3456, 2234, 2.0f);
	CHECK(!resolutions.empty());
	CHECK(resolutions.front().width == 3456 && resolutions.front().height == 2234);
	CHECK(resolutions.front().label == "3456 \xC3\x97 2234 (native)");
	// Its size in points
	CHECK(WithHeight(resolutions, 1117) != nullptr);
	const Resolution* hd = WithHeight(resolutions, 1080);
	CHECK(hd != nullptr && hd->width == 1670 && hd->label == "1670 \xC3\x97 1080 (1080p)");
	// Tallest first, even widths, at the display's aspect ratio
	for (size_t i = 0; i < resolutions.size(); i++)
	{
		const Resolution& resolution = resolutions[i];
		if (i > 0)
			CHECK(resolution.height < resolutions[i - 1].height);
		CHECK(resolution.width % 2 == 0);
		CHECK(std::abs((double)resolution.width / resolution.height - 3456.0 / 2234.0) < 0.005);
	}
}

TEST(ResolutionsOfA1080pDisplay)
{
	const std::vector<Resolution> resolutions = ResolutionsFor(1920, 1080, 1.0f);
	CHECK(resolutions.size() == 3);
	CHECK(resolutions[0].height == 1080 && resolutions[0].label == "1920 \xC3\x97 1080 (native)");
	CHECK(resolutions[1].width == 1600 && resolutions[1].height == 900);
	CHECK(resolutions[2].width == 1280 && resolutions[2].height == 720);
}

TEST(ResolutionsOfA4KDisplayAtTwice)
{
	// Its size in points is 1080p, offered once
	const std::vector<Resolution> resolutions = ResolutionsFor(3840, 2160, 2.0f);
	int hd = 0;
	for (const Resolution& resolution : resolutions)
		hd += resolution.height == 1080 ? 1 : 0;
	CHECK(hd == 1);
	CHECK(WithHeight(resolutions, 1440) != nullptr && WithHeight(resolutions, 1440)->width == 2560);
}

TEST(ResolutionsThatFit)
{
	// A window inside a 3456 × 2234 display's work area, less its title bar
	const std::vector<Resolution> resolutions = ResolutionsFor(3456, 2234, 2.0f, 3456, 2100);
	CHECK(WithHeight(resolutions, 2234) == nullptr);
	CHECK(!resolutions.empty() && resolutions.front().height == 1800);
	CHECK(ResolutionsFor(0, 0, 1.0f).empty());
}

TEST(RayMarchScaleFollowsQualityAndResolution)
{
	DisplaySettings& display = GetDisplaySettings();
	const DisplaySettings saved = display;
	// A Retina display: High ray-marches a pixel a point, at any resolution's share of the display
	display.displayScale = 2.0f;
	display.volumetricQuality = VolumetricQuality::High;
	CHECK_NEAR(RayMarchScale(1.0f), 0.5f, 1e-6);
	CHECK_NEAR(RayMarchScale(0.75f), 0.375f, 1e-6);
	display.volumetricQuality = VolumetricQuality::Low;
	CHECK_NEAR(RayMarchScale(1.0f), 0.25f, 1e-6);
	// Never above the scene's resolution
	display.volumetricQuality = VolumetricQuality::Maximum;
	CHECK_NEAR(RayMarchScale(1.0f), 1.0f, 1e-6);
	display.displayScale = 1.0f;
	display.volumetricQuality = VolumetricQuality::Ultra;
	CHECK_NEAR(RayMarchScale(1.0f), 1.0f, 1e-6);
	display = saved;
}
