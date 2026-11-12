#include "SV/UI/Widgets.hpp"

#include <algorithm>
#include <cmath>

#include "SV/UI/Icons.hpp"
#include "SV/UI/Theme.hpp"

namespace SV::UI
{
	namespace
	{
		// How long a toast shows (s), and fades in and out at either end
		constexpr double TOAST_SECONDS = 4.5;
		constexpr double TOAST_FADE = 0.3;
		constexpr size_t MAX_TOASTS = 4;

		// The label column of the setting rows, in font sizes
		constexpr float LABEL_COLUMN = 8.5f;

		void RowLabel(const char* label, const char* tooltip)
		{
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted(label);
			if (tooltip != nullptr)
				ImGui::SetItemTooltip("%s", tooltip);
			ImGui::SameLine(ImGui::GetFontSize() * LABEL_COLUMN);
			ImGui::SetNextItemWidth(-FLT_MIN);
		}

		ImVec4 Mix(const ImVec4& a, const ImVec4& b, const float t)
		{
			return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t,
			              a.w + (b.w - a.w) * t);
		}

		// The glyph of a label that is one character (an icon) in the current font, or null
		const ImFontGlyph* FindIconGlyph(const char* text)
		{
			const auto* bytes = (const unsigned char*)text;
			unsigned int c = 0;
			size_t length = 0;
			if (bytes[0] < 0x80) {
				c = bytes[0];
				length = 1;
			} else if ((bytes[0] & 0xE0) == 0xC0 && (bytes[1] & 0xC0) == 0x80) {
				c = ((bytes[0] & 0x1Fu) << 6) | (bytes[1] & 0x3Fu);
				length = 2;
			} else if ((bytes[0] & 0xF0) == 0xE0 && (bytes[1] & 0xC0) == 0x80 && (bytes[2] & 0xC0) == 0x80) {
				c = ((bytes[0] & 0x0Fu) << 12) | ((bytes[1] & 0x3Fu) << 6) | (bytes[2] & 0x3Fu);
				length = 3;
			}
			if (length == 0 || c == 0 || text[length] != '\0')
				return nullptr;
			return ImGui::GetFontBaked()->FindGlyphNoFallback((ImWchar)c);
		}
	}

	bool IconButton(const char* icon, const char* tooltip, const bool active, float size)
	{
		if (size <= 0.0f)
			size = ImGui::GetFrameHeight();
		if (active) {
			ImGui::PushStyleColor(ImGuiCol_Button, Colours::ACCENT_SOFT);
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.45f, 0.62f, 1.0f, 0.32f));
			ImGui::PushStyleColor(ImGuiCol_Text, Colours::ACCENT);
		}
		// (The label is drawn here rather than by the button: it centres a label by its advance,
		// and the icons' drawn shapes aren't all centred in theirs)
		ImGui::PushID(icon);
		const bool pressed = ImGui::Button("##Icon", ImVec2(size, size));
		ImGui::PopID();
		const ImVec2 min = ImGui::GetItemRectMin();
		const ImVec2 max = ImGui::GetItemRectMax();
		const ImVec2 centre((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
		ImVec2 position;
		if (const ImFontGlyph* glyph = FindIconGlyph(icon); glyph != nullptr && glyph->Visible)
			position = ImVec2(centre.x - (glyph->X0 + glyph->X1) * 0.5f, centre.y - (glyph->Y0 + glyph->Y1) * 0.5f);
		else {
			const ImVec2 textSize = ImGui::CalcTextSize(icon);
			position = ImVec2(centre.x - textSize.x * 0.5f, centre.y - textSize.y * 0.5f);
		}
		ImGui::GetWindowDrawList()->AddText(ImVec2(std::round(position.x), std::round(position.y)),
		                                    ImGui::GetColorU32(ImGuiCol_Text), icon);
		if (active)
			ImGui::PopStyleColor(3);
		if (tooltip != nullptr && tooltip[0] != '\0')
			ImGui::SetItemTooltip("%s", tooltip);
		return pressed;
	}

	bool IconToggle(const char* icon, const char* tooltip, bool* value, const float size)
	{
		if (!IconButton(icon, tooltip, *value, size))
			return false;
		*value = !*value;
		return true;
	}

	bool PillButton(const char* icon, const char* label, const bool primary)
	{
		ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, ImGui::GetFrameHeight() * 0.5f);
		if (primary) {
			ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.45f, 0.62f, 1.0f, 0.30f));
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.45f, 0.62f, 1.0f, 0.45f));
			ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.45f, 0.62f, 1.0f, 0.60f));
		}
		std::string text;
		if (icon != nullptr) {
			text = icon;
			text += "  ";
		}
		text += label;
		const bool pressed = ImGui::Button(text.c_str());
		if (primary)
			ImGui::PopStyleColor(3);
		ImGui::PopStyleVar();
		return pressed;
	}

	bool SegmentedControl(const char* id, int* value, const char* const labels[], const int count)
	{
		ImGui::PushID(id);
		bool changed = false;
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(2.0f * GetScale(), 0.0f));
		for (int i = 0; i < count; i++) {
			if (i > 0)
				ImGui::SameLine();
			const bool selected = *value == i;
			if (selected) {
				ImGui::PushStyleColor(ImGuiCol_Button, Colours::ACCENT_SOFT);
				ImGui::PushStyleColor(ImGuiCol_Text, Colours::ACCENT);
			}
			if (ImGui::Button(labels[i]) && !selected) {
				*value = i;
				changed = true;
			}
			if (selected)
				ImGui::PopStyleColor(2);
		}
		ImGui::PopStyleVar();
		ImGui::PopID();
		return changed;
	}

	bool SliderRow(const char* label, float* value, const float min, const float max,
	               const char* format, const ImGuiSliderFlags flags, const char* tooltip)
	{
		ImGui::PushID(label);
		RowLabel(label, tooltip);
		const bool changed = ImGui::SliderFloat("##Value", value, min, max, format, flags);
		if (tooltip != nullptr)
			ImGui::SetItemTooltip("%s", tooltip);
		ImGui::PopID();
		return changed;
	}

	bool ToggleRow(const char* label, bool* value, const char* tooltip)
	{
		ImGui::PushID(label);
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(label);
		if (tooltip != nullptr)
			ImGui::SetItemTooltip("%s", tooltip);
		ImGui::SameLine(ImGui::GetFontSize() * LABEL_COLUMN);
		const bool changed = Switch("##Value", value);
		if (tooltip != nullptr)
			ImGui::SetItemTooltip("%s", tooltip);
		ImGui::PopID();
		return changed;
	}

	bool ComboRow(const char* label, int* value, const char* const items[], const int count,
	              const char* tooltip)
	{
		ImGui::PushID(label);
		RowLabel(label, tooltip);
		const bool changed = ImGui::Combo("##Value", value, items, count);
		if (tooltip != nullptr)
			ImGui::SetItemTooltip("%s", tooltip);
		ImGui::PopID();
		return changed;
	}

	bool Switch(const char* id, bool* value)
	{
		const float height = ImGui::GetFrameHeight() * 0.8f;
		const float width = height * 1.8f;
		const ImVec2 start = ImGui::GetCursorScreenPos();
		const float offsetY = (ImGui::GetFrameHeight() - height) * 0.5f;
		const bool pressed = ImGui::InvisibleButton(id, ImVec2(width, ImGui::GetFrameHeight()));
		if (pressed)
			*value = !*value;

		// The knob slides across as it changes
		ImGuiStorage* storage = ImGui::GetStateStorage();
		const ImGuiID key = ImGui::GetItemID();
		float t = storage->GetFloat(key, *value ? 1.0f : 0.0f);
		t = Approach(t, *value ? 1.0f : 0.0f, 18.0f);
		storage->SetFloat(key, t);

		ImDrawList* drawList = ImGui::GetWindowDrawList();
		const ImVec2 min(start.x, start.y + offsetY);
		const ImVec2 max(start.x + width, start.y + offsetY + height);
		const ImVec4 off = ImGui::IsItemHovered() ? ImVec4(1.0f, 1.0f, 1.0f, 0.18f) : ImVec4(1.0f, 1.0f, 1.0f, 0.12f);
		const ImVec4 on = ImGui::IsItemHovered() ? ImVec4(0.50f, 0.66f, 1.0f, 0.95f) : ImVec4(0.45f, 0.62f, 1.0f, 0.85f);
		drawList->AddRectFilled(min, max, ImGui::GetColorU32(Mix(off, on, t)), height * 0.5f);
		const float radius = height * 0.5f - 2.0f * GetScale();
		const ImVec2 knob(min.x + height * 0.5f + t * (width - height), min.y + height * 0.5f);
		drawList->AddCircleFilled(knob, radius, IM_COL32(245, 247, 252, 255));
		return pressed;
	}

	void SectionLabel(const char* text)
	{
		ImGui::Dummy(ImVec2(0.0f, 2.0f * GetScale()));
		PushSemiBold(SMALL_FONT_SIZE);
		ImGui::PushStyleColor(ImGuiCol_Text, Colours::TEXT_DIM);
		ImGui::TextUnformatted(text);
		ImGui::PopStyleColor();
		PopFont();
	}

	void Hint(const char* text)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, Colours::TEXT_DIM);
		ImGui::PushTextWrapPos(0.0f);
		ImGui::TextUnformatted(text);
		ImGui::PopTextWrapPos();
		ImGui::PopStyleColor();
	}

	void KeyCap(const char* key)
	{
		PushSmall();
		const ImVec2 textSize = ImGui::CalcTextSize(key);
		const float padX = 5.0f * GetScale();
		const float height = textSize.y + 4.0f * GetScale();
		const ImVec2 size(std::max(textSize.x + 2.0f * padX, height), height);
		PopFont();
		// (Centred on the line of body text it is on)
		const float lineHeight = ImGui::GetTextLineHeight();
		ImVec2 start = ImGui::GetCursorScreenPos();
		ImGui::Dummy(ImVec2(size.x, lineHeight));
		start.y += (lineHeight - size.y) * 0.5f;
		PushSmall();
		ImDrawList* drawList = ImGui::GetWindowDrawList();
		const ImVec2 end(start.x + size.x, start.y + size.y);
		drawList->AddRectFilled(start, end, IM_COL32(255, 255, 255, 20), 4.0f * GetScale());
		drawList->AddRect(start, end, IM_COL32(255, 255, 255, 40), 4.0f * GetScale());
		drawList->AddText(ImVec2(start.x + (size.x - textSize.x) * 0.5f, start.y + (size.y - textSize.y) * 0.5f),
		                  ImGui::GetColorU32(ImGuiCol_Text), key);
		PopFont();
	}

	bool BeginHud(const char* name, const ImVec2 position, const ImVec2 pivot, const float alpha,
	              const ImGuiWindowFlags flags, const ImGuiWindowFlags removeFlags)
	{
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		ImGui::SetNextWindowViewport(viewport->ID);
		ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + position.x, viewport->WorkPos.y + position.y),
		                        ImGuiCond_Always, pivot);
		ImGui::PushStyleVar(ImGuiStyleVar_Alpha, std::clamp(alpha, 0.0f, 1.0f));
		const bool open = ImGui::Begin(name, nullptr, (HUD_WINDOW_FLAGS & ~removeFlags) | flags);
		return open;
	}

	void EndHud()
	{
		ImGui::End();
		ImGui::PopStyleVar();
	}

	void ShadowedText(ImDrawList* drawList, const ImVec2 position, const ImU32 colour, const char* text)
	{
		const ImU32 alpha = (colour >> IM_COL32_A_SHIFT) & 0xFF;
		const ImU32 shadow = IM_COL32(0, 0, 0, alpha * 3 / 4);
		drawList->AddText(ImVec2(position.x + 1.0f, position.y + 1.0f), shadow, text);
		drawList->AddText(position, colour, text);
	}

	void Toasts::Push(std::string text, const Kind kind)
	{
		toasts.push_back({ std::move(text), kind, ImGui::GetTime(), nextId++ });
		while (toasts.size() > MAX_TOASTS)
			toasts.pop_front();
	}

	void Toasts::Draw(const ImVec2 bottomRight)
	{
		const double now = ImGui::GetTime();
		while (!toasts.empty() && now - toasts.front().time > TOAST_SECONDS)
			toasts.pop_front();

		float y = bottomRight.y;
		const float spacing = 8.0f * GetScale();
		for (size_t i = toasts.size(); i-- > 0;) {
			const Toast& toast = toasts[i];
			const double age = now - toast.time;
			const float alpha = (float)std::clamp(std::min(age, TOAST_SECONDS - age) / TOAST_FADE, 0.0, 1.0);
			const char* icon = toast.kind == Kind::Success   ? ICON_CHECK
			                   : toast.kind == Kind::Warning ? ICON_ALERT
			                                                 : ICON_INFO;
			const ImVec4 colour = toast.kind == Kind::Success   ? Colours::SUCCESS
			                      : toast.kind == Kind::Warning ? Colours::WARNING
			                                                    : Colours::ACCENT;
			ImGui::SetNextWindowSizeConstraints(ImVec2(0.0f, 0.0f), ImVec2(ImGui::GetFontSize() * 28.0f, FLT_MAX));
			const std::string name = "##Toast" + std::to_string(toast.id);
			if (BeginHud(name.c_str(), ImVec2(bottomRight.x, y), ImVec2(1.0f, 1.0f), alpha,
			             ImGuiWindowFlags_NoInputs)) {
				ImGui::TextColored(colour, "%s", icon);
				ImGui::SameLine();
				ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26.0f);
				ImGui::TextUnformatted(toast.text.c_str());
				ImGui::PopTextWrapPos();
				y -= ImGui::GetWindowHeight() + spacing;
			}
			EndHud();
		}
	}

	float Approach(const float value, const float target, const float rate)
	{
		const float t = 1.0f - std::exp(-rate * ImGui::GetIO().DeltaTime);
		const float next = value + (target - value) * t;
		return std::abs(next - target) < 1e-3f ? target : next;
	}
}
