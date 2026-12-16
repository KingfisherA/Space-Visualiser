// The heads-up display's time bar
#include "SV/Application/Application.hpp"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>

#include "Dahlia/Events/KeyEvents.h"
#include "Dahlia/Graphics/Framebuffer.h"
#include "Dahlia/Graphics/Texture.h"
#include "Dahlia/Platform/GPUContext.h"
#include "SV/Application/ApplicationInternal.hpp"
#include "SV/Application/UI/HudInternal.hpp"
#include "SV/Application/SplashScreen.hpp"
#include "SV/Graphics/DisplaySettings.hpp"
#include "SV/UI/Icons.hpp"
#include "SV/UI/Theme.hpp"
#include "SV/UI/Widgets.hpp"
#include "SV/Universe/Moon.hpp"
#include "SV/Universe/MoonData.hpp"
#include "SV/Universe/PlanetarySystem.hpp"
#include "SV/Universe/SmallBodies.hpp"
#include "SV/Universe/Star.hpp"

namespace SV
{
	using namespace Hud;

	// ---- Time -----------------------------------------------------------------------------

	void Application::RenderTimeBar()
	{
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		const float margin = GetHudMargin();
		if (!UI::BeginHud("##TimeBar",
						  ImVec2(viewport->WorkSize.x * 0.5f,
								 viewport->WorkSize.y - margin),
						  ImVec2(0.5f, 1.0f), hudAlpha))
		{
			UI::EndHud();
			return;
		}

		// Backwards, pause and forwards
		if (UI::IconButton(ICON_REWIND, "Run time backwards (R)",
						   !paused && timeDirection < 0))
		{
			timeDirection = -1;
			paused = false;
		}
		ImGui::SameLine(0.0f, 2.0f * UI::GetScale());
		if (UI::IconButton(paused ? ICON_PLAY : ICON_PAUSE,
						   paused ? "Run (Space)" : "Pause (Space)", paused))
			paused = !paused;
		ImGui::SameLine(0.0f, 2.0f * UI::GetScale());
		if (UI::IconButton(ICON_FAST_FORWARD, "Run time forwards (R)",
						   !paused && timeDirection > 0))
		{
			timeDirection = 1;
			paused = false;
		}

		// The date: click to go to another
		ImGui::SameLine();
		const std::string date = FormatDate(solarSystem->GetTime());
		UI::PushSemiBold();
		ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
		const std::string dateLabel = std::string(ICON_CALENDAR "  ") + date;
		if (ImGui::Button(dateLabel.c_str()))
		{
			ImGui::OpenPopup("Date");
			// (Without its " UTC")
			std::snprintf(dateInput.data(), dateInput.size(), "%s",
						  date.substr(0, date.rfind(' ')).c_str());
			dateInputInvalid = false;
		}
		ImGui::PopStyleColor();
		UI::PopFont();
		const bool preciseDate =
			solarSystem->GetTime() >= Universe::FIRST_PRECISE_DAY &&
			solarSystem->GetTime() <= Universe::LAST_PRECISE_DAY;
		ImGui::SetItemTooltip(preciseDate
								  ? "Go to another date"
								  : "Go to another date\nThis far from the present "
									"the planets are placed less precisely, and "
									"where the moons are along their orbits is "
									"extrapolated");
		if (ImGui::BeginPopup("Date"))
		{
			UI::SectionLabel("GO TO A DATE (UTC)");
			if (ImGui::IsWindowAppearing())
				ImGui::SetKeyboardFocusHere();
			ImGui::SetNextItemWidth(ImGui::CalcTextSize("0000-00-00 00:00").x +
									ImGui::GetStyle().FramePadding.x * 4.0f);
			bool go = ImGui::InputTextWithHint("##Date", "YYYY-MM-DD HH:MM",
											   dateInput.data(), dateInput.size(),
											   ImGuiInputTextFlags_EnterReturnsTrue);
			ImGui::SameLine();
			go |= UI::PillButton(nullptr, "Go", true);
			if (go)
			{
				const std::optional<double> days = ParseDate(dateInput.data());
				dateInputInvalid = !days.has_value();
				if (days)
				{
					SetDate(*days);
					ImGui::CloseCurrentPopup();
				}
			}
			if (dateInputInvalid)
				ImGui::TextColored(UI::Colours::WARNING,
								   ICON_ALERT "  Not a date: YYYY-MM-DD or YYYY-MM-DD HH:MM");
			UI::Hint("From 3000 BC to 3000 AD (most precise from 1800 to 2050). "
					 "Years before 1 AD are counted from a year 0: 1 BC is 0000, "
					 "44 BC is -0043.");
			if (UI::PillButton(ICON_CLOCK, "Now"))
			{
				SetDate(Universe::DaysSinceJ2000Now());
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();
		}

		// How fast time runs, and presets for it
		ImGui::SameLine();
		ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
		const std::string rate =
			(timeDirection < 0 ? "-" : "") + FormatRate(daysPerSecond);
		ImGui::SliderFloat("##Rate", &daysPerSecond, MIN_DAYS_PER_SECOND,
						   MAX_DAYS_PER_SECOND, rate.c_str(),
						   ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_NoInput);
		ImGui::SetItemTooltip("How fast time runs (, halves it and . doubles it). "
							  "The planets move under their gravity in steps of an "
							  "hour at most.");
		ImGui::SameLine(0.0f, 2.0f * UI::GetScale());
		if (UI::IconButton(ICON_CHEVRON_UP, "Time scale presets"))
			ImGui::OpenPopup("RatePresets");
		if (ImGui::BeginPopup("RatePresets"))
		{
			for (const RatePreset& preset : RATE_PRESETS)
			{
				if (ImGui::MenuItem(preset.name, nullptr,
									std::abs(daysPerSecond / preset.daysPerSecond - 1.0f) <
										0.01f))
				{
					daysPerSecond = preset.daysPerSecond;
					paused = false;
				}
			}
			ImGui::EndPopup();
		}
		timeBarHeight = ImGui::GetWindowHeight();
		timeBarWidth = ImGui::GetWindowWidth();
		UI::EndHud();
	}
}
