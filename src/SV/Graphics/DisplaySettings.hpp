#pragma once
#include <algorithm>

namespace SV
{
	// How HDR radiance is mapped to the display (mirrors TONE_MAP_* in Shaders/Include/ToneMapping.glsl)
	enum class ToneMapOperator
	{
		Exponential, // 1 - exp(-x): the original curve, soft highlights
		Reinhard,    // x / (1 + x)
		Aces,        // Narkowicz's fit of the ACES filmic curve: more contrast, saturated highlights
		AgX,         // Troy Sobotka's AgX: highlights desaturating towards white, as film does
		Count
	};

	// How the window is shown (mirrors DH::DisplayMode)
	enum class WindowMode
	{
		Windowed,
		Fullscreen,
		Count
	};

	// How finely the ray-marched scenes (black holes, pulsars, nebulae, galaxies' glow and the star
	// test) are rendered, relative to the scene's resolution
	enum class VolumetricQuality
	{
		Low,
		Medium,
		High, // As many pixels as the display has points (half the pixels each way on a Retina display)
		Ultra,
		Maximum, // Every pixel of the scene (on a Retina display)
		Count
	};

	// Display settings shared by every scene
	struct DisplaySettings
	{
		ToneMapOperator toneMap = ToneMapOperator::Exponential;
		// Adapt the exposure to what is in view (the exposure sliders become a compensation)
		bool autoExposure = false;
		// A window, or covering the screen (borderless, at the display's own video mode)
		WindowMode windowMode = WindowMode::Windowed;
		// Fullscreen, the scene's resolution: this many pixels tall, at the screen's aspect ratio,
		// scaled up to fill it (the interface stays at the display's resolution). 0 for the
		// display's own resolution.
		int fullscreenHeight = 0;
		// Windowed, the window's back buffer height picked from the resolutions (its width at the
		// display's aspect ratio). 0 once the window is sized by hand. The scene is always
		// rendered at the window's own resolution.
		int windowedHeight = 0;
		// The scene's pixels per point of the window this frame: the display's (2 on a high
		// density display) unless fullscreen at a lower resolution, when it may be below 1. What
		// is sized in pixels (stars' points, markers, labels, picking) is sized in points, so it
		// looks the same at any resolution: renderers turn their pixel sizes and angles into
		// points by it.
		float pixelScale = 1.0f;
		// The display's own pixels per point (2 on a Retina display), at any resolution
		float displayScale = 1.0f;
		VolumetricQuality volumetricQuality = VolumetricQuality::High;
	};

	inline DisplaySettings& GetDisplaySettings()
	{
		static DisplaySettings settings;
		return settings;
	}

	// The opacity to draw a line of this opacity at: lines are a pixel wide, so at more pixels a point
	// they cover less of the screen, and are drawn more opaque to look as they would at a pixel a
	// point
	inline float LineOpacity(const float opacity)
	{
		return std::min(opacity * GetDisplaySettings().pixelScale, 1.0f);
	}

	// The ray-marched scenes' resolution for each quality, as a fraction of a pixel a point at the
	// display's own resolution
	inline float VolumetricQualityFactor(const VolumetricQuality quality)
	{
		constexpr float FACTORS[] = { 0.5f, 0.75f, 1.0f, 1.5f, 2.0f };
		return FACTORS[std::clamp((int)quality, 0, (int)VolumetricQuality::Count - 1)];
	}

	// A ray-marched renderer's resolution (a fraction of the scene's) for a fraction `scale` of a
	// pixel a point: at the volumetric quality, and in proportion to the scene's resolution (a
	// fullscreen scene at half the display's resolution is ray-marched at half the resolution
	// too), never above the scene's own
	inline float RayMarchScale(const float scale)
	{
		const DisplaySettings& settings = GetDisplaySettings();
		return std::min(scale * VolumetricQualityFactor(settings.volumetricQuality) /
		                    std::max(settings.displayScale, 1.0f),
		                1.0f);
	}
}
