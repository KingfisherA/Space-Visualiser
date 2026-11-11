#pragma once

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
	};

	inline DisplaySettings& GetDisplaySettings()
	{
		static DisplaySettings settings;
		return settings;
	}
}
