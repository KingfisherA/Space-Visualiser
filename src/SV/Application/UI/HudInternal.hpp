#pragma once
// What the heads-up display's source files (Hud.cpp, TopBar.cpp, TimeBar.cpp, LayerBar.cpp) share:
// its sizes and timings, and the helpers more than one of them uses
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <string>

#include <imgui.h>

#include "Dahlia/Events/KeyEvents.h"

namespace SV::Hud
{
	// The display's distance from the window's edges, and between its windows
	// (points)
	inline constexpr float HUD_MARGIN = 12.0f;
	// The search field's width (font sizes), and the results it lists
	inline constexpr float SEARCH_WIDTH = 19.0f;
	inline constexpr size_t SEARCH_RESULTS_SHOWN = 12;
	inline constexpr size_t MAX_RECENT_SEARCHES = 6;
	// Fading the display while the mouse is still (when chosen): after this long
	// (s), to this opacity
	inline constexpr double IDLE_SECONDS = 3.0;
	inline constexpr float IDLE_ALPHA = 0.12f;
	// How long the hint to show the display again shows after hiding it (s)
	inline constexpr double HIDDEN_HINT_SECONDS = 2.5;
	// How long the window has to go to or from fullscreen when asked (s): macOS
	// animates it
	inline constexpr double DISPLAY_MODE_SECONDS = 3.0;

	// The time scale's presets (days per second)
	struct RatePreset
	{
		const char* name;
		float daysPerSecond;
	};
	inline constexpr RatePreset RATE_PRESETS[] = {
		{ "Real time", 1.0f / 86400.0f },
		{ "1 minute a second", 1.0f / 1440.0f },
		{ "1 hour a second", 1.0f / 24.0f },
		{ "1 day a second", 1.0f },
		{ "1 week a second", 7.0f },
		{ "1 month a second", 30.44f },
		{ "1 year a second", 365.25f },
		{ "10 years a second", 3652.5f }
	};

	// The time scale as it reads best ("3 hours/s")
	inline std::string FormatRate(const float daysPerSecond)
	{
		const double seconds = (double)daysPerSecond * 86400.0;
		char text[48];
		if (std::abs(seconds - 1.0) < 0.05)
			return "Real time";
		if (seconds < 90.0)
			std::snprintf(text, sizeof(text), "%.3g s/s", seconds);
		else if (seconds < 5400.0)
			std::snprintf(text, sizeof(text), "%.3g min/s", seconds / 60.0);
		else if (seconds < 0.999 * 86400.0)
			std::snprintf(text, sizeof(text), "%.3g hours/s", seconds / 3600.0);
		else if (std::abs(daysPerSecond - 1.0f) < 0.005f)
			return "1 day/s";
		else if (daysPerSecond < 14.0f)
			std::snprintf(text, sizeof(text), "%.3g days/s", daysPerSecond);
		else if (daysPerSecond < 60.0f)
			std::snprintf(text, sizeof(text), "%.3g weeks/s", daysPerSecond / 7.0);
		else if (daysPerSecond < 547.0f)
			std::snprintf(text, sizeof(text), "%.3g months/s", daysPerSecond / 30.44);
		else
			std::snprintf(text, sizeof(text), "%.3g years/s", daysPerSecond / 365.25);
		return text;
	}

#ifdef __APPLE__
	inline constexpr int COMMAND_MOD = DH::MOD_BIT_SUPER;
	inline constexpr const char* COMMAND_NAME = "Cmd";
#else
	inline constexpr int COMMAND_MOD = DH::MOD_BIT_CONTROL;
	inline constexpr const char* COMMAND_NAME = "Ctrl";
#endif

	// Moves the search's selection with the up and down keys
	inline int SearchCallback(ImGuiInputTextCallbackData* data)
	{
		if (data->EventFlag == ImGuiInputTextFlags_CallbackHistory)
		{
			int& selection = *static_cast<int*>(data->UserData);
			selection += data->EventKey == ImGuiKey_UpArrow ? -1 : 1;
		}
		return 0;
	}
}
