#include "SV/UI/Theme.hpp"

#include "SV/UI/Icons.hpp"

namespace SV::UI
{
	namespace
	{
		// Fonts/*.ttf, embedded by sv_embed_files (see src/SV/CMakeLists.txt)
		const unsigned char INTER_REGULAR[] =
#include "Inter-Regular.ttf.inc"
			;
		const unsigned char INTER_SEMIBOLD[] =
#include "Inter-SemiBold.ttf.inc"
			;
		const unsigned char LUCIDE[] =
#include "Lucide.ttf.inc"
			;

		Fonts fonts;
		float themeScale = 1.0f;

		// A text font with the icons merged into it
		ImFont* AddFont(const unsigned char* data, const int size, const float scale)
		{
			ImGuiIO& io = ImGui::GetIO();
			ImFontConfig config;
			// (The data is in the executable: the atlas mustn't free it)
			config.FontDataOwnedByAtlas = false;
			ImFont* font = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(data), size,
			                                              FONT_SIZE * scale, &config);

			// The icons, a little larger than the text and centred on its capitals
			ImFontConfig icons;
			icons.FontDataOwnedByAtlas = false;
			icons.MergeMode = true;
			icons.PixelSnapH = true;
			icons.GlyphOffset = ImVec2(0.0f, 1.5f * scale);
			icons.GlyphMinAdvanceX = FONT_SIZE * scale;
			static const ImWchar ICON_RANGES[] = { (ImWchar)Icons::FIRST, (ImWchar)Icons::LAST, 0 };
			icons.GlyphRanges = ICON_RANGES;
			io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(LUCIDE), (int)sizeof(LUCIDE),
			                               FONT_SIZE * scale, &icons);
			return font;
		}
	}

	const Fonts& GetFonts() { return fonts; }

	float GetScale() { return themeScale; }

	void LoadFonts(const float scale)
	{
		fonts.regular = AddFont(INTER_REGULAR, (int)sizeof(INTER_REGULAR), scale);
		fonts.semiBold = AddFont(INTER_SEMIBOLD, (int)sizeof(INTER_SEMIBOLD), scale);
		ImGui::GetIO().FontDefault = fonts.regular;
		ImGui::GetStyle().FontSizeBase = FONT_SIZE * scale;
	}

	void PushSemiBold(const float size)
	{
		ImGui::PushFont(fonts.semiBold, size * themeScale);
	}

	void PushSmall()
	{
		ImGui::PushFont(nullptr, SMALL_FONT_SIZE * themeScale);
	}

	void PopFont()
	{
		ImGui::PopFont();
	}

	void ApplyTheme(const float scale)
	{
		themeScale = scale;
		ImGuiStyle& style = ImGui::GetStyle();
		const float fontSize = style.FontSizeBase;
		style = ImGuiStyle();
		ImGui::StyleColorsDark(&style);
		style.FontSizeBase = fontSize;

		style.WindowPadding = ImVec2(12.0f, 10.0f);
		style.FramePadding = ImVec2(8.0f, 5.0f);
		style.CellPadding = ImVec2(6.0f, 3.0f);
		style.ItemSpacing = ImVec2(8.0f, 7.0f);
		style.ItemInnerSpacing = ImVec2(6.0f, 4.0f);
		style.IndentSpacing = 16.0f;
		style.ScrollbarSize = 10.0f;
		style.GrabMinSize = 10.0f;

		style.WindowBorderSize = 1.0f;
		style.ChildBorderSize = 1.0f;
		style.PopupBorderSize = 1.0f;
		style.FrameBorderSize = 0.0f;
		style.TabBorderSize = 0.0f;
		style.SeparatorTextBorderSize = 1.0f;

		style.WindowRounding = 10.0f;
		style.ChildRounding = 8.0f;
		style.FrameRounding = 6.0f;
		style.PopupRounding = 8.0f;
		style.ScrollbarRounding = 8.0f;
		style.GrabRounding = 6.0f;
		style.TabRounding = 6.0f;

		style.WindowTitleAlign = ImVec2(0.0f, 0.5f);
		style.WindowMenuButtonPosition = ImGuiDir_None;
		style.SeparatorTextPadding = ImVec2(0.0f, 4.0f);
		style.DisplaySafeAreaPadding = ImVec2(4.0f, 4.0f);

		using namespace Colours;
		ImVec4* c = style.Colors;
		auto Alpha = [](ImVec4 colour, const float alpha) {
			colour.w = alpha;
			return colour;
		};
		c[ImGuiCol_Text] = TEXT;
		c[ImGuiCol_TextDisabled] = TEXT_DIM;
		c[ImGuiCol_WindowBg] = PANEL;
		c[ImGuiCol_ChildBg] = ImVec4(1.0f, 1.0f, 1.0f, 0.02f);
		c[ImGuiCol_PopupBg] = PANEL_SOLID;
		c[ImGuiCol_Border] = BORDER;
		c[ImGuiCol_BorderShadow] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);

		c[ImGuiCol_FrameBg] = ImVec4(1.0f, 1.0f, 1.0f, 0.06f);
		c[ImGuiCol_FrameBgHovered] = ImVec4(1.0f, 1.0f, 1.0f, 0.10f);
		c[ImGuiCol_FrameBgActive] = ImVec4(1.0f, 1.0f, 1.0f, 0.14f);

		c[ImGuiCol_TitleBg] = PANEL_SOLID;
		c[ImGuiCol_TitleBgActive] = PANEL_SOLID;
		c[ImGuiCol_TitleBgCollapsed] = PANEL_SOLID;
		c[ImGuiCol_MenuBarBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);

		c[ImGuiCol_ScrollbarBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
		c[ImGuiCol_ScrollbarGrab] = ImVec4(1.0f, 1.0f, 1.0f, 0.14f);
		c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(1.0f, 1.0f, 1.0f, 0.22f);
		c[ImGuiCol_ScrollbarGrabActive] = ImVec4(1.0f, 1.0f, 1.0f, 0.30f);

		c[ImGuiCol_CheckMark] = ACCENT;
		c[ImGuiCol_SliderGrab] = Alpha(ACCENT, 0.85f);
		c[ImGuiCol_SliderGrabActive] = ACCENT;

		c[ImGuiCol_Button] = ImVec4(1.0f, 1.0f, 1.0f, 0.06f);
		c[ImGuiCol_ButtonHovered] = ImVec4(1.0f, 1.0f, 1.0f, 0.12f);
		c[ImGuiCol_ButtonActive] = Alpha(ACCENT, 0.35f);

		c[ImGuiCol_Header] = Alpha(ACCENT, 0.18f);
		c[ImGuiCol_HeaderHovered] = ImVec4(1.0f, 1.0f, 1.0f, 0.08f);
		c[ImGuiCol_HeaderActive] = Alpha(ACCENT, 0.28f);

		c[ImGuiCol_Separator] = BORDER;
		c[ImGuiCol_SeparatorHovered] = Alpha(ACCENT, 0.5f);
		c[ImGuiCol_SeparatorActive] = ACCENT;
		c[ImGuiCol_ResizeGrip] = ImVec4(1.0f, 1.0f, 1.0f, 0.05f);
		c[ImGuiCol_ResizeGripHovered] = Alpha(ACCENT, 0.5f);
		c[ImGuiCol_ResizeGripActive] = ACCENT;

		c[ImGuiCol_Tab] = ImVec4(1.0f, 1.0f, 1.0f, 0.0f);
		c[ImGuiCol_TabHovered] = ImVec4(1.0f, 1.0f, 1.0f, 0.10f);
		c[ImGuiCol_TabSelected] = Alpha(ACCENT, 0.22f);
		c[ImGuiCol_TabSelectedOverline] = ACCENT;
		c[ImGuiCol_TabDimmed] = ImVec4(1.0f, 1.0f, 1.0f, 0.0f);
		c[ImGuiCol_TabDimmedSelected] = Alpha(ACCENT, 0.14f);
		c[ImGuiCol_TabDimmedSelectedOverline] = Alpha(ACCENT, 0.5f);

		c[ImGuiCol_TableHeaderBg] = ImVec4(1.0f, 1.0f, 1.0f, 0.04f);
		c[ImGuiCol_TableBorderStrong] = BORDER;
		c[ImGuiCol_TableBorderLight] = ImVec4(1.0f, 1.0f, 1.0f, 0.04f);
		c[ImGuiCol_TableRowBgAlt] = ImVec4(1.0f, 1.0f, 1.0f, 0.025f);

		c[ImGuiCol_TextSelectedBg] = Alpha(ACCENT, 0.35f);
		c[ImGuiCol_NavCursor] = Alpha(ACCENT, 0.8f);
		c[ImGuiCol_ModalWindowDimBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.45f);

		style.ScaleAllSizes(scale);
	}
}
