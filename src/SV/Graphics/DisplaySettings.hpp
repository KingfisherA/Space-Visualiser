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

	// Display settings shared by every scene
	struct DisplaySettings
	{
		ToneMapOperator toneMap = ToneMapOperator::Exponential;
		// Adapt the exposure to what is in view (the exposure sliders become a compensation)
		bool autoExposure = false;
		// Render the scene at the display's own resolution (on a high density display, twice the
		// points' resolution each way), rather than one pixel a point. The ray-marched scenes (black
		// holes, nebulae, galaxies' glow, the star test) stay at a pixel a point either way.
		bool nativeResolution = true;
		// The scene's pixels per point of the window this frame (1 unless nativeResolution is set
		// on a high density display). What is sized in pixels (stars' points, markers, labels,
		// picking) is sized in points, so it looks the same at either resolution: renderers turn
		// their pixel sizes and angles into points by it.
		float pixelScale = 1.0f;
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

	// A ray-marched renderer's resolution (a fraction of the target's) for a fraction `scale` of a
	// pixel a point: as costly at any pixel scale
	inline float RayMarchScale(const float scale)
	{
		return scale / GetDisplaySettings().pixelScale;
	}
}
