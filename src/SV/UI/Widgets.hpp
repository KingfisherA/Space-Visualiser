#pragma once

#include <deque>
#include <string>

#include <imgui.h>

// The interface's own widgets, on top of ImGui's: icon buttons, chips, labelled setting rows, the
// floating windows of the heads-up display, and toasts
namespace SV::UI
{
	// A square button showing an icon (highlighted while active), with a tooltip
	bool IconButton(const char* icon, const char* tooltip, bool active = false, float size = 0.0f);
	// An icon button that toggles a value
	bool IconToggle(const char* icon, const char* tooltip, bool* value, float size = 0.0f);
	// A rounded button with an icon and a label (in the accent colour if primary)
	bool PillButton(const char* icon, const char* label, bool primary = false);
	// Buttons in a row, one selected
	bool SegmentedControl(const char* id, int* value, const char* const labels[], int count);

	// Setting rows: the label in a column on the left (its tooltip on it and on the widget), the
	// widget filling the rest
	bool SliderRow(const char* label, float* value, float min, float max, const char* format = "%.2f",
	               ImGuiSliderFlags flags = 0, const char* tooltip = nullptr);
	bool ToggleRow(const char* label, bool* value, const char* tooltip = nullptr);
	bool ComboRow(const char* label, int* value, const char* const items[], int count,
	              const char* tooltip = nullptr);
	// A switch (a sliding toggle) in place of a checkbox
	bool Switch(const char* id, bool* value);
	// A small, dim heading over a group of rows
	void SectionLabel(const char* text);
	// Wrapped, dim text
	void Hint(const char* text);
	// A keyboard key, as on a key cap
	void KeyCap(const char* key);

	// The floating windows of the heads-up display: no title bar, sized to their contents, placed
	// at a point of the main viewport (pivot: the window's point placed there, in [0, 1]). alpha
	// fades the whole window.
	constexpr ImGuiWindowFlags HUD_WINDOW_FLAGS =
		ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove |
		ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing;
	bool BeginHud(const char* name, ImVec2 position, ImVec2 pivot, float alpha = 1.0f,
	              ImGuiWindowFlags flags = 0, ImGuiWindowFlags removeFlags = 0);
	void EndHud();

	// Text over the scene, with a dark shadow so it shows over bright bodies as well as space
	void ShadowedText(ImDrawList* drawList, ImVec2 position, ImU32 colour, const char* text);

	// Messages that show for a few seconds in a corner of the display
	class Toasts
	{
	public:
		enum class Kind
		{
			Info,
			Success,
			Warning
		};
		void Push(std::string text, Kind kind = Kind::Info);
		// Stacked up from a point (the bottom right of where they go)
		void Draw(ImVec2 bottomRight);

	private:
		struct Toast
		{
			std::string text;
			Kind kind;
			double time;
			unsigned int id;
		};
		std::deque<Toast> toasts;
		unsigned int nextId = 0;
	};

	// Eases a value towards a target (each second covering most of the distance)
	[[nodiscard]] float Approach(float value, float target, float rate = 12.0f);
}
