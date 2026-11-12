#pragma once

#include <imgui.h>

// The interface's look: its fonts (Inter, with the Lucide icons merged in) and the style and
// colours of its windows and widgets
namespace SV::UI
{
	// Font sizes (before the display's scale): body text, small print, and headings
	constexpr float FONT_SIZE = 14.5f;
	constexpr float SMALL_FONT_SIZE = 12.5f;
	constexpr float HEADING_FONT_SIZE = 18.0f;

	struct Fonts
	{
		ImFont* regular = nullptr;
		ImFont* semiBold = nullptr;
	};
	[[nodiscard]] const Fonts& GetFonts();

	// Adds the fonts (embedded in the executable) and makes the regular one the default. ImGui
	// works in points on macOS, and in pixels elsewhere: scale is the display's content scale
	// where it works in pixels (1 on macOS).
	void LoadFonts(float scale);
	// The style and colours of the interface, at the display's scale (as LoadFonts)
	void ApplyTheme(float scale);
	// The scale passed to ApplyTheme (for sizes given in points)
	[[nodiscard]] float GetScale();

	namespace Colours
	{
		// The accent (selected and active things): the blue of the planets' orbits
		constexpr ImVec4 ACCENT{ 0.45f, 0.62f, 1.0f, 1.0f };
		constexpr ImVec4 ACCENT_SOFT{ 0.45f, 0.62f, 1.0f, 0.22f };
		constexpr ImVec4 TEXT{ 0.92f, 0.93f, 0.96f, 1.0f };
		constexpr ImVec4 TEXT_DIM{ 0.60f, 0.63f, 0.70f, 1.0f };
		constexpr ImVec4 PANEL{ 0.055f, 0.065f, 0.09f, 0.93f };
		constexpr ImVec4 PANEL_SOLID{ 0.07f, 0.08f, 0.11f, 0.97f };
		constexpr ImVec4 BORDER{ 1.0f, 1.0f, 1.0f, 0.08f };
		constexpr ImVec4 WARNING{ 1.0f, 0.62f, 0.45f, 1.0f };
		constexpr ImVec4 SUCCESS{ 0.55f, 0.86f, 0.62f, 1.0f };
	}

	// Pushes the semi-bold font at a size (before the display's scale)
	void PushSemiBold(float size = FONT_SIZE);
	void PushSmall();
	void PopFont();
}
