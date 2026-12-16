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
		// The most the ray-marched scenes are rendered at (see adaptiveQuality)
		VolumetricQuality volumetricQuality = VolumetricQuality::High;
		// Lower the ray-marched scenes' resolution while frames take longer than the display's
		// refresh (or the frame rate cap), down to a little below Low's, and raise it again when
		// there is time to spare
		bool adaptiveQuality = true;
		// Wait for the display's refresh to show each frame (off, frames show as soon as they are
		// drawn)
		bool vsync = true;
		// The most frames a second (0 for no cap)
		int frameRateCap = 0;
		// At most 30 frames a second, with volumetric quality Low at most, to save power
		bool batterySaver = false;
		// At most 30 frames a second while time is paused and nothing has moved for a few seconds
		bool idleThrottle = true;

		// Set each frame, not saved: the fraction of the volumetric quality's resolution the
		// adaptive quality draws at (1 for all of it), and whether a scene was ray-marched
		float adaptiveScale = 1.0f;
		bool rayMarched = false;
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

	inline VolumetricQuality GetVolumetricQuality()
	{
		const DisplaySettings& settings = GetDisplaySettings();
		return settings.batterySaver ? std::min(settings.volumetricQuality, VolumetricQuality::Low)
		                             : settings.volumetricQuality;
	}

	// The frames a second to keep to: the cap (30 with the battery saver), or 0 for none
	inline int GetFrameRateCap()
	{
		const DisplaySettings& settings = GetDisplaySettings();
		if (settings.batterySaver)
			return settings.frameRateCap > 0 ? std::min(settings.frameRateCap, 30) : 30;
		return settings.frameRateCap;
	}

	// A ray-marched renderer's resolution (a fraction of the scene's) for a fraction `scale` of a
	// pixel a point: at the volumetric quality, scaled by the adaptive quality, and in proportion
	// to the scene's resolution (a fullscreen scene at half the display's resolution is
	// ray-marched at half the resolution too), never above the scene's own. Marks the frame as
	// ray-marched, for the adaptive quality, unless `adaptive` is false (for a ray march that is
	// cached, so costs little, and whose cache a change of resolution would throw away).
	inline float RayMarchScale(const float scale, const bool adaptive = true)
	{
		DisplaySettings& settings = GetDisplaySettings();
		settings.rayMarched |= adaptive;
		return std::min(scale * VolumetricQualityFactor(GetVolumetricQuality()) *
		                    (adaptive ? settings.adaptiveScale : 1.0f) /
		                    std::max(settings.displayScale, 1.0f),
		                1.0f);
	}
}
