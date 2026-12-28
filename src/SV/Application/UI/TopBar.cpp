// The heads-up display's top bar: the menu, the search and the trail of where the camera is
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

	// ---- The top bar ----------------------------------------------------------------

	void Application::RenderTopBar()
	{
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		const float margin = GetHudMargin();

		// On the right: browse, screenshot, settings and help
		if (UI::BeginHud("##TopBarRight", ImVec2(viewport->WorkSize.x - margin, margin),
						 ImVec2(1.0f, 0.0f), hudAlpha))
		{
			ActionButton("browse");
			ImGui::SameLine();
			ActionButton("screenshot");
			ImGui::SameLine();
			ActionButton("settings");
			ImGui::SameLine();
			ActionButton("help");
			topBarRightWidth = ImGui::GetWindowWidth();
		}
		UI::EndHud();

		// On the left: the menu, the search and where the camera is
		if (UI::BeginHud("##TopBar", ImVec2(margin, margin), ImVec2(0.0f, 0.0f),
						 hudAlpha))
		{
			if (UI::IconButton(ICON_MENU, "Menu"))
				ImGui::OpenPopup("MainMenu");
			// (Under its button)
			ImGui::SetNextWindowPos(
				ImVec2(ImGui::GetItemRectMin().x,
					   ImGui::GetItemRectMax().y + ImGui::GetStyle().WindowPadding.y +
						   0.5f * margin),
				ImGuiCond_Appearing);
			if (ImGui::BeginPopup("MainMenu"))
			{
				RenderMainMenu();
				ImGui::EndPopup();
			}
			ImGui::SameLine();
			const float available = viewport->WorkSize.x - 3.0f * margin -
									topBarRightWidth - ImGui::GetFrameHeight() -
									4.0f * ImGui::GetStyle().ItemSpacing.x;
			RenderSearch(std::clamp(available * 0.5f, ImGui::GetFontSize() * 8.0f,
									ImGui::GetFontSize() * SEARCH_WIDTH));
			ImGui::SameLine();
			RenderBreadcrumb();
		}
		UI::EndHud();
	}

	void Application::RenderMainMenu()
	{
		if (ImGui::BeginMenu(ICON_GO_TO "  Go to"))
		{
			if (ImGui::MenuItem(ICON_SUN "  The solar system, from above"))
				GoToOverview();
			ImGui::Separator();
			// The Sun and planets, each planet's regular moons in a menu of its own
			for (size_t i = 0; i < namedBodies.size(); i++)
			{
				const NamedBody& namedBody = namedBodies[i];
				if (!namedBody.parent.empty() || IsDwarfPlanet(namedBody.name) ||
					namedBody.body->GetType() == CelestrialBodyType::Comet ||
					namedBody.body->GetType() == CelestrialBodyType::Spacecraft ||
					namedBody.body->GetType() == CelestrialBodyType::Satellite)
					continue;
				std::vector<size_t> moons;
				for (size_t j = i + 1;
					 j < namedBodies.size() && namedBodies[j].parent == namedBody.name;
					 j++)
				{
					if (static_cast<const Moon&>(*namedBodies[j].body).GetData().regular)
						moons.push_back(j);
				}
				const std::string label =
					std::string(GetBodyIcon(namedBody.body->GetType())) + "  " +
					namedBody.name;
				if (moons.empty())
				{
					if (ImGui::MenuItem(label.c_str()))
						GoToBody(i);
					continue;
				}
				if (ImGui::BeginMenu(label.c_str()))
				{
					if (ImGui::MenuItem(namedBody.name.c_str()))
						GoToBody(i);
					ImGui::Separator();
					for (const size_t j : moons)
					{
						if (ImGui::MenuItem(namedBodies[j].name.c_str()))
							GoToBody(j);
					}
					ImGui::EndMenu();
				}
			}
			if (ImGui::BeginMenu(ICON_EARTH "  Dwarf planets"))
			{
				for (size_t i = 0; i < namedBodies.size(); i++)
				{
					if (namedBodies[i].parent.empty() && IsDwarfPlanet(namedBodies[i].name) &&
						ImGui::MenuItem(namedBodies[i].name.c_str()))
						GoToBody(i);
				}
				ImGui::EndMenu();
			}
			if (ImGui::BeginMenu(ICON_COMET "  Comets"))
			{
				for (size_t i = 0; i < namedBodies.size(); i++)
				{
					if (namedBodies[i].body->GetType() == CelestrialBodyType::Comet &&
						ImGui::MenuItem(namedBodies[i].name.c_str()))
						GoToBody(i);
				}
				ImGui::EndMenu();
			}
			if (ImGui::BeginMenu(ICON_ROCKET "  Spacecraft"))
			{
				for (size_t i = 0; i < namedBodies.size(); i++)
				{
					if (namedBodies[i].body->GetType() == CelestrialBodyType::Spacecraft &&
						ImGui::MenuItem(namedBodies[i].name.c_str(), nullptr, false,
										IsBodyShown(*namedBodies[i].body)))
						GoToBody(i);
				}
				ImGui::EndMenu();
			}
			ImGui::Separator();
			if (ImGui::BeginMenu(ICON_PLACE "  Places in the universe"))
			{
				RenderPlaces();
				ImGui::EndMenu();
			}
			ImGui::Separator();
			ActionMenuItem("browse");
			ActionMenuItem("search");
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu(ICON_BOOKMARK "  Bookmarks"))
		{
			if (ImGui::MenuItem(ICON_BOOKMARK_PLUS "  Bookmark this view", nullptr,
								false, sceneMode == SceneMode::SolarSystem))
				AddBookmark("");
			if (!bookmarks.empty())
				ImGui::Separator();
			for (size_t i = 0; i < bookmarks.size(); i++)
			{
				ImGui::PushID((int)i);
				if (ImGui::MenuItem(bookmarks[i].name.c_str()))
					GoToBookmark(bookmarks[i]);
				ImGui::SetItemTooltip("%s%s%s", bookmarks[i].body.c_str(),
									  bookmarks[i].body.empty() ? "" : ", ",
									  FormatDate(bookmarks[i].days).c_str());
				ImGui::PopID();
			}
			ImGui::Separator();
			if (ImGui::MenuItem("      Manage bookmarks..."))
			{
				showBrowse = true;
				browseTabRequest = BROWSE_TAB_BOOKMARKS;
			}
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu(ICON_LAYERS "  View"))
		{
			for (const char* id : { "labels", "orbits", "grid", "constellations",
									"asteroids", "cometTails", "spacecraft", "satellites", "universe" })
				ActionMenuItem(id);
			if (ImGui::BeginMenu(ICON_GLOBE "  Sky grid"))
			{
				const char* names[] = { "None", "Equatorial", "Ecliptic", "Galactic" };
				for (int i = 0; i < (int)SkyGrid::Count; i++)
				{
					if (ImGui::MenuItem(names[i], nullptr, (int)skyGrid == i))
						skyGrid = (SkyGrid)i;
				}
				ImGui::EndMenu();
			}
			ImGui::Separator();
			ActionMenuItem("fullscreen");
			ActionMenuItem("hideInterface");
			ImGui::MenuItem("      Fade the interface when idle", nullptr, &idleFade);
			ImGui::Separator();
			ActionMenuItem("exposureUp");
			ActionMenuItem("exposureDown");
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu(ICON_CLOCK "  Time", sceneMode == SceneMode::SolarSystem))
		{
			for (const char* id : { "pause", "reverse", "slower", "faster", "now" })
				ActionMenuItem(id);
			ImGui::EndMenu();
		}
		ImGui::Separator();
		ActionMenuItem("screenshot");
		ActionMenuItem("settings");
		ActionMenuItem("help");
		ActionMenuItem("about");
		ImGui::Separator();
		if (ImGui::BeginMenu(ICON_DEVELOPER "  Developer"))
		{
			ActionMenuItem("developer");
			ImGui::Separator();
			for (int i = 0; i < (int)SceneMode::Count; i++)
			{
				if (ImGui::MenuItem(GetSceneName((SceneMode)i), nullptr,
									(int)sceneMode == i) &&
					(int)sceneMode != i)
				{
					SetSceneMode((SceneMode)i);
					if ((SceneMode)i != SceneMode::SolarSystem)
						showDeveloper = true;
				}
			}
			ImGui::EndMenu();
		}
	}

	// ---- Search -------------------------------------------------------------------------

	void Application::BuildSearchIndex()
	{
		searchIndex.Clear();
		for (size_t i = 0; i < namedBodies.size(); i++)
		{
			const NamedBody& namedBody = namedBodies[i];
			UI::SearchEntry entry;
			entry.source = UI::SearchEntry::Source::Body;
			entry.index = i;
			entry.name = namedBody.name;
			entry.kind = GetBodyKind(namedBody);
			// The Sun, then the planets, the dwarf planets and comets, and the moons
			// by size
			const CelestrialBodyType type = namedBody.body->GetType();
			entry.priority =
				type == CelestrialBodyType::Star ? 1000.0f
				: type == CelestrialBodyType::Moon
					? (float)static_cast<const Moon&>(*namedBody.body).GetData().radiusKm /
						  10.0f
				: type == CelestrialBodyType::Satellite ? 300.0f
				: IsDwarfPlanet(namedBody.name) || type == CelestrialBodyType::Comet ||
						type == CelestrialBodyType::Spacecraft
					? 400.0f
					: 900.0f;
			searchIndex.Add(std::move(entry));
		}
		searchIndexHasCatalogue = catalogue != nullptr;
		if (catalogue == nullptr)
			return;
		for (size_t i = 0; i < catalogue->landmarks.size(); i++)
		{
			const CatalogueLandmark& landmark = catalogue->landmarks[i];
			UI::SearchEntry entry;
			entry.source = UI::SearchEntry::Source::Landmark;
			entry.index = i;
			entry.name = landmark.name;
			entry.kind = GetCatalogueKindName(landmark.kind);
			entry.description = landmark.description;
			entry.priority = landmark.priority;
			searchIndex.Add(std::move(entry));
		}
	}

	void Application::ActivateSearchEntry(const UI::SearchEntry& entry)
	{
		if (entry.source == UI::SearchEntry::Source::Body)
			GoToBody(entry.index);
		else
			GoToLandmark(entry.index);
		// Remembered, latest first
		recentSearches.erase(
			std::remove(recentSearches.begin(), recentSearches.end(), entry.name),
			recentSearches.end());
		recentSearches.insert(recentSearches.begin(), entry.name);
		if (recentSearches.size() > MAX_RECENT_SEARCHES)
			recentSearches.resize(MAX_RECENT_SEARCHES);
		landmarkFilter[0] = '\0';
		searchOpen = false;
		ImGui::ClearActiveID();
	}

	void Application::RenderSearch(const float width)
	{
		if (focusSearch)
		{
			ImGui::SetKeyboardFocusHere();
			focusSearch = false;
			searchOpen = true;
		}
		const std::string hint =
			std::string(ICON_SEARCH "  Find anything") +
			(width > ImGui::GetFontSize() * 14.0f
				 ? "     " + std::string(COMMAND_NAME) + "+K"
				 : "");
		ImGui::SetNextItemWidth(width);
		ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, ImGui::GetFrameHeight() * 0.5f);
		const bool entered = ImGui::InputTextWithHint(
			"##Search", hint.c_str(), landmarkFilter.data(), landmarkFilter.size(),
			ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll |
				ImGuiInputTextFlags_CallbackHistory,
			SearchCallback, &searchSelection);
		ImGui::PopStyleVar();
		ImGui::SetItemTooltip("Find a planet, moon, comet, star, nebula, galaxy, "
							  "cluster, pulsar or black hole by name");
		const bool active = ImGui::IsItemActive();
		if (ImGui::IsItemActivated() || ImGui::IsItemEdited())
			searchSelection = 0;
		if (active)
			searchOpen = true;
		const ImVec2 below(ImGui::GetItemRectMin().x,
						   ImGui::GetItemRectMax().y + GetHudMargin());

		// Closed by a click elsewhere, or Esc
		if (searchOpen && !active && !searchResultsHovered &&
			(ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
			 ImGui::IsMouseClicked(ImGuiMouseButton_Right)))
			searchOpen = false;
		if (searchOpen && ImGui::IsKeyPressed(ImGuiKey_Escape, false))
			searchOpen = false;

		if (entered)
		{
			const std::vector<const UI::SearchEntry*>& results =
				searchIndex.Find(landmarkFilter.data(), SEARCH_RESULTS_SHOWN);
			if (!results.empty())
				ActivateSearchEntry(*results[(size_t)std::clamp(
					searchSelection, 0, (int)results.size() - 1)]);
			return;
		}
		if (searchOpen)
		{
			const ImGuiViewport* viewport = ImGui::GetMainViewport();
			RenderSearchResults(ImVec2(below.x - viewport->WorkPos.x,
									   below.y - viewport->WorkPos.y),
								std::max(width, ImGui::GetFontSize() * SEARCH_WIDTH));
		}
		else
		{
			searchResultsHovered = false;
		}
	}

	void Application::RenderSearchResults(const ImVec2 position, const float width)
	{
		ImGui::SetNextWindowSize(ImVec2(width, 0.0f));
		ImGui::PushStyleColor(ImGuiCol_WindowBg, UI::Colours::PANEL_SOLID);
		const bool open = UI::BeginHud("##SearchResults", position, ImVec2(0.0f, 0.0f),
									   1.0f, 0, ImGuiWindowFlags_AlwaysAutoResize);
		ImGui::PopStyleColor();
		if (!open)
		{
			UI::EndHud();
			return;
		}
		searchResultsHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
		ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());

		// A row: its icon, name and kind
		auto Row = [this](const UI::SearchEntry& entry, const bool selected)
		{
			const char* icon =
				entry.source == UI::SearchEntry::Source::Body
					? GetBodyIcon(namedBodies[entry.index].body->GetType())
					: ICON_STAR;
			if (entry.source == UI::SearchEntry::Source::Landmark)
			{
				const CatalogueKind kind = catalogue->landmarks[entry.index].kind;
				icon = kind == CatalogueKind::Galaxy ? ICON_SPARKLE
					   : kind == CatalogueKind::OpenCluster ||
							   kind == CatalogueKind::GlobularCluster
						   ? ICON_CONSTELLATIONS
					   : kind == CatalogueKind::PlanetaryNebula ||
							   kind == CatalogueKind::HIIRegion ||
							   kind == CatalogueKind::SupernovaRemnant
						   ? ICON_FLAME
					   : kind == CatalogueKind::PlanetarySystem ? ICON_ORBIT
					   : kind == CatalogueKind::Star            ? ICON_STAR
																: ICON_ATOM;
			}
			ImGui::PushID(entry.name.c_str());
			ImGui::PushID((int)entry.index);
			const std::string label = std::string(icon) + "  " + entry.name;
			const bool clicked = ImGui::Selectable(label.c_str(), selected,
												   ImGuiSelectableFlags_None);
			if (selected)
				ImGui::SetScrollHereY();
			if (!entry.description.empty())
				ImGui::SetItemTooltip("%s", entry.description.c_str());
			// Its kind on the right, shortened (or left out) where the name leaves too
			// little room
			const float room = ImGui::GetContentRegionMax().x -
							   ImGui::CalcTextSize(label.c_str()).x -
							   3.0f * ImGui::GetStyle().ItemSpacing.x;
			std::string kind = entry.kind;
			if (ImGui::CalcTextSize(kind.c_str()).x > room)
				kind = kind.substr(0, kind.find(" ("));
			const float kindWidth = ImGui::CalcTextSize(kind.c_str()).x;
			if (kindWidth <= room)
			{
				ImGui::SameLine(ImGui::GetContentRegionMax().x - kindWidth);
				ImGui::TextDisabled("%s", kind.c_str());
			}
			ImGui::PopID();
			ImGui::PopID();
			return clicked;
		};

		const std::string query = landmarkFilter.data();
		if (query.empty())
		{
			// The places last gone to, then some to start with
			const UI::SearchEntry* chosen = nullptr;
			if (!recentSearches.empty())
			{
				UI::SectionLabel("RECENT");
				for (const std::string& name : recentSearches)
				{
					const std::vector<const UI::SearchEntry*>& found =
						searchIndex.Find(name, 1);
					if (!found.empty() && found.front()->name == name &&
						Row(*found.front(), false))
						chosen = found.front();
				}
			}
			UI::SectionLabel("SUGGESTIONS");
			for (const char* name :
				 { "Jupiter", "Saturn", "Halley", "Sagittarius A*", "Andromeda Galaxy",
				   "Orion Nebula", "Betelgeuse", "TRAPPIST-1" })
			{
				const std::vector<const UI::SearchEntry*>& found =
					searchIndex.Find(name, 1);
				if (!found.empty() && UI::ToLower(found.front()->name).find(UI::ToLower(name)) == 0)
				{
					if (Row(*found.front(), false))
						chosen = found.front();
				}
			}
			if (!searchIndexHasCatalogue)
				ImGui::TextDisabled(ICON_LOADING "  The catalogues are still loading...");
			// (Found again: the index's results change with each search above)
			if (chosen != nullptr)
			{
				const UI::SearchEntry entry = *chosen;
				ActivateSearchEntry(entry);
			}
			UI::EndHud();
			return;
		}

		const std::vector<const UI::SearchEntry*>& results =
			searchIndex.Find(query, SEARCH_RESULTS_SHOWN);
		searchSelection =
			results.empty() ? 0 : std::clamp(searchSelection, 0, (int)results.size() - 1);
		const UI::SearchEntry* chosen = nullptr;
		ImGui::BeginChild("##Results", ImVec2(0.0f, 0.0f),
						  ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_NavFlattened,
						  ImGuiWindowFlags_NoBackground);
		for (size_t i = 0; i < results.size(); i++)
		{
			if (Row(*results[i], (int)i == searchSelection))
				chosen = results[i];
		}
		ImGui::EndChild();
		if (results.empty())
			ImGui::TextDisabled(searchIndexHasCatalogue
									? "Nothing found"
									: ICON_LOADING "  Nothing found yet: the "
												   "catalogues are still loading");
		else
			ImGui::TextDisabled("Up and down to choose, Enter to go");
		if (chosen != nullptr)
		{
			const UI::SearchEntry entry = *chosen;
			ActivateSearchEntry(entry);
		}
		UI::EndHud();
	}

	// ---- Where the camera is -----------------------------------------------------------

	void Application::RenderBreadcrumb()
	{
		// A part of the trail: a button that goes there (if it does anything)
		bool first = true;
		auto Part = [&](const char* icon, const std::string& label,
						const std::function<void()>& go)
		{
			if (!first)
			{
				ImGui::SameLine(0.0f, ImGui::GetStyle().ItemSpacing.x * 0.5f);
				ImGui::AlignTextToFramePadding();
				ImGui::TextDisabled(ICON_CHEVRON_RIGHT);
				ImGui::SameLine(0.0f, ImGui::GetStyle().ItemSpacing.x * 0.5f);
			}
			first = false;
			const std::string text =
				(icon != nullptr ? std::string(icon) + " " : std::string()) + label;
			ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
			ImGui::PushID(label.c_str());
			if (ImGui::Button(text.c_str()) && go)
				go();
			ImGui::PopID();
			ImGui::PopStyleColor();
		};

		if (sceneMode != SceneMode::SolarSystem)
		{
			Part(ICON_TEST, "Test scenes", [this]
				 { showDeveloper = true; });
			Part(nullptr, GetSceneName(sceneMode), {});
			return;
		}

		const double sunDistance = GetSunDistance();
		const double parsecs = sunDistance / PARSEC_IN_UNITS;
		if (IsSolarSystemShown())
		{
			Part(ICON_SUN, "Solar system", [this]
				 { GoToOverview(); });
			const sRef<CelestrialBody>& focus = isTravelling ? travelBody : followBody;
			for (size_t i = 0; i < namedBodies.size() && focus != nullptr; i++)
			{
				const NamedBody& namedBody = namedBodies[i];
				if (namedBody.body != focus || focus == lightSource)
					continue;
				if (!namedBody.parent.empty())
				{
					for (size_t j = 0; j < namedBodies.size(); j++)
					{
						if (namedBodies[j].parent.empty() &&
							namedBodies[j].name == namedBody.parent)
							Part(nullptr, namedBody.parent, [this, j]
								 { GoToBody(j); });
					}
				}
				Part(nullptr, namedBody.name, [this, i]
					 { SelectBody(i); });
			}
		}
		else
		{
			// Out in the universe: the scale of the view, then where the camera went
			Part(ICON_SUN, "Solar system", [this]
				 { GoToOverview(); });
			if (parsecs > 30.0)
				Part(ICON_SPARKLE, "Milky Way", [this]
					 { MoveTo(lightSource->GetPosition() + GetGalacticCentre() * PARSEC_IN_UNITS,
							  (float)(60000.0 * PARSEC_IN_UNITS)); });
			if (parsecs > 60000.0)
				Part(nullptr, "Local Group", [this]
					 { MoveTo(lightSource->GetPosition(), (float)(3.0e6 * PARSEC_IN_UNITS)); });
			if (parsecs > 3.0e6)
				Part(nullptr, "Nearby universe", [this]
					 { MoveTo(lightSource->GetPosition(), (float)(2.5e8 * PARSEC_IN_UNITS)); });
			if (lastLandmark && catalogue != nullptr &&
				*lastLandmark < catalogue->landmarks.size() && universeAnchor)
			{
				const CatalogueLandmark& landmark = catalogue->landmarks[*lastLandmark];
				const size_t index = *lastLandmark;
				Part(nullptr, landmark.name, [this, index]
					 { SelectLandmark(index); });
			}
		}

		// How far from the Sun, if there is room for it before the buttons on the
		// right
		const std::string distance = FormatLength(sunDistance) + " from the Sun";
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		ImGui::SameLine();
		const float limit = viewport->WorkPos.x + viewport->WorkSize.x -
							2.0f * GetHudMargin() - topBarRightWidth -
							ImGui::GetStyle().WindowPadding.x;
		if (ImGui::GetCursorScreenPos().x + ImGui::CalcTextSize(distance.c_str()).x <
			limit)
		{
			ImGui::AlignTextToFramePadding();
			ImGui::TextDisabled("%s", distance.c_str());
		}
		else
		{
			ImGui::Dummy(ImVec2(0.0f, 0.0f));
		}
	}
}
