// The About window: the icon, author and version, and the credits of everything Space Visualiser uses
#include "SV/Application/Application.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

#include <imgui.h>

#include "Dahlia/Graphics/Texture.h"
#include "SV/Application/SplashScreen.hpp"
#include "SV/Application/UI/HudInternal.hpp"
#include "SV/UI/Icons.hpp"
#include "SV/UI/Theme.hpp"
#include "SV/UI/Widgets.hpp"

namespace SV
{
	using namespace Hud;

	namespace
	{
		// credits.txt, embedded by sv_embed_files (see src/SV/CMakeLists.txt)
		const unsigned char CREDITS[] =
#include "credits.txt.inc"
			;

		// Sizes in font sizes
		constexpr float ABOUT_WIDTH = 46.0f;
		constexpr float ABOUT_HEIGHT = 44.0f;
		constexpr float ICON_SIZE = 8.0f;
		// (As UI::HEADING_FONT_SIZE)
		constexpr float TITLE_FONT_SIZE = 24.0f;

		// Places the next item, this wide, in the middle of the window
		void CentreNext(const float width)
		{
			const float space = ImGui::GetContentRegionAvail().x - width;
			ImGui::SetCursorPosX(std::floor(ImGui::GetCursorPosX() + std::max(0.5f * space, 0.0f)));
		}

		void CentredText(const char* text, const ImVec4& colour)
		{
			CentreNext(ImGui::CalcTextSize(text).x);
			ImGui::TextColored(colour, "%s", text);
		}

		// The lines of the credits (one starting with "# " is a heading)
		const std::vector<std::string>& GetCreditLines()
		{
			static const std::vector<std::string> lines = []
			{
				std::vector<std::string> split;
				std::string_view text(reinterpret_cast<const char*>(CREDITS), sizeof(CREDITS));
				while (!text.empty())
				{
					const size_t end = std::min(text.find('\n'), text.size());
					std::string_view line = text.substr(0, end);
					// (A checkout on Windows may end them with \r\n)
					if (line.ends_with('\r'))
						line.remove_suffix(1);
					split.emplace_back(line);
					text.remove_prefix(std::min(end + 1, text.size()));
				}
				return split;
			}();
			return lines;
		}

		// Scrolls the current window with Page Up and Down, Home, End and the arrow keys
		void ScrollWithKeys()
		{
			const float page = ImGui::GetWindowHeight() - 2.0f * ImGui::GetTextLineHeightWithSpacing();
			const float line = 3.0f * ImGui::GetTextLineHeightWithSpacing();
			const float lines = (float)ImGui::IsKeyPressed(ImGuiKey_DownArrow) - (float)ImGui::IsKeyPressed(ImGuiKey_UpArrow);
			const float pages = (float)ImGui::IsKeyPressed(ImGuiKey_PageDown) - (float)ImGui::IsKeyPressed(ImGuiKey_PageUp);
			if (ImGui::IsKeyPressed(ImGuiKey_Home))
				ImGui::SetScrollY(0.0f);
			else if (ImGui::IsKeyPressed(ImGuiKey_End))
				ImGui::SetScrollY(ImGui::GetScrollMaxY());
			else if (lines != 0.0f || pages != 0.0f)
				ImGui::SetScrollY(std::clamp(ImGui::GetScrollY() + lines * line + pages * page, 0.0f, ImGui::GetScrollMaxY()));
		}
	}

	void Application::RenderAboutWindow()
	{
		if (!showAbout)
			return;
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		const float margin = GetHudMargin();
		const float fontSize = ImGui::GetFontSize();
		ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
									   viewport->WorkPos.y + viewport->WorkSize.y * 0.5f),
								ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
		// (Smaller in a small window: the credits take what height is left)
		ImGui::SetNextWindowSize(
			ImVec2(std::min(ABOUT_WIDTH * fontSize, viewport->WorkSize.x - 2.0f * margin),
				   std::min(ABOUT_HEIGHT * fontSize, viewport->WorkSize.y - 4.0f * margin)),
			ImGuiCond_Appearing);
		ImGui::PushStyleColor(ImGuiCol_WindowBg, UI::Colours::PANEL_SOLID);
		const bool open = ImGui::Begin(ICON_INFO "  About###About", &showAbout,
									   ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
										   ImGuiWindowFlags_NoDocking);
		ImGui::PopStyleColor();
		if (!open)
		{
			ImGui::End();
			return;
		}

		if (aboutIcon == nullptr)
			aboutIcon = LoadAppIcon();
		if (aboutIcon != nullptr)
		{
			const float size = ICON_SIZE * fontSize;
			CentreNext(size);
			ImGui::Image((ImTextureID)aboutIcon->GetImGuiID(), ImVec2(size, size));
		}
		UI::PushSemiBold(TITLE_FONT_SIZE);
		CentredText("Space Visualiser", UI::Colours::TEXT);
		UI::PopFont();
		CentredText("By Kingfishera", UI::Colours::TEXT);
		CentredText("Version " SV_VERSION, UI::Colours::TEXT_DIM);
		UI::SectionLabel("CREDITS");

		// (The keys that scroll it are below: ImGui's own work only once it is stepped into with Enter)
		const bool focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
		if (ImGui::BeginChild("Credits", ImVec2(0.0f, 0.0f),
							  ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoNav))
		{
			if (focused)
				ScrollWithKeys();
			ImGui::PushTextWrapPos(0.0f);
			for (const std::string& line : GetCreditLines())
			{
				if (line.starts_with("# "))
				{
					UI::PushSemiBold();
					ImGui::TextColored(UI::Colours::ACCENT, "%s", line.c_str() + 2);
					UI::PopFont();
				}
				else if (line.empty())
					ImGui::Spacing();
				else
					ImGui::TextUnformatted(line.data(), line.data() + line.size());
			}
			ImGui::PopTextWrapPos();
		}
		ImGui::EndChild();
		ImGui::End();
	}
}
