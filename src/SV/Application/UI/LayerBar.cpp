// The heads-up display's toolbar of layers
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

	// ---- The layer toolbar ----------------------------------------------------------

	void Application::RenderLayerBar()
	{
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		const float margin = GetHudMargin();
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,
							ImVec2(6.0f * UI::GetScale(), 6.0f * UI::GetScale()));
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,
							ImVec2(4.0f * UI::GetScale(), 4.0f * UI::GetScale()));
		const bool open =
			UI::BeginHud("##LayerBar", ImVec2(margin, viewport->WorkSize.y * 0.5f),
						 ImVec2(0.0f, 0.5f), hudAlpha);
		ImGui::PopStyleVar(2);
		if (!open)
		{
			UI::EndHud();
			return;
		}
		const float size = ImGui::GetFrameHeight() * 1.2f;
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,
							ImVec2(4.0f * UI::GetScale(), 4.0f * UI::GetScale()));
		for (const char* id :
			 { "labels", "orbits", "grid", "asteroids", "cometTails", "spacecraft", "satellites",
			   "constellations" })
		{
			const Action* action = FindAction(id);
			if (action == nullptr || (action->available && !action->available()))
				continue;
			const std::string shortcut = GetShortcutText(*action);
			const std::string tooltip = std::string(action->label) + "  (" + shortcut +
										")\n" + (action->tooltip ? action->tooltip : "");
			ImGui::PushID(id);
			if (UI::IconButton(action->icon, tooltip.c_str(), action->isOn(), size))
				action->run();
			ImGui::PopID();
		}
		if (UI::IconButton(ICON_GLOBE,
						   "Sky grid\nLines of right ascension and declination, of "
						   "ecliptic or of galactic longitude and latitude",
						   skyGrid != SkyGrid::None, size))
			ImGui::OpenPopup("SkyGrid");
		if (ImGui::BeginPopup("SkyGrid"))
		{
			UI::SectionLabel("SKY GRID");
			const char* names[] = { "None", "Equatorial", "Ecliptic", "Galactic" };
			for (int i = 0; i < (int)SkyGrid::Count; i++)
			{
				if (ImGui::MenuItem(names[i], nullptr, (int)skyGrid == i))
					skyGrid = (SkyGrid)i;
			}
			ImGui::EndPopup();
		}
		ImGui::Separator();
		if (UI::IconButton(ICON_LAYERS, "The universe's layers", false, size))
			ImGui::OpenPopup("SkyLayers");
		if (ImGui::BeginPopup("SkyLayers"))
		{
			RenderSkyLayers();
			ImGui::EndPopup();
		}
		ImGui::PopStyleVar();
		UI::EndHud();
	}

	void Application::RenderSkyLayers()
	{
		UI::SectionLabel("THE UNIVERSE");
		UI::ToggleRow("Show it", &showUniverse,
					  "The stars, the Milky Way, other galaxies, nebulae, pulsars and "
					  "black holes of the catalogues, seen as you zoom out of the "
					  "solar system");
		if (universeRenderer == nullptr)
		{
			ImGui::TextDisabled(pendingCatalogue.valid()
									? ICON_LOADING "  Loading the catalogues..."
									: "No catalogues loaded");
			return;
		}
		ImGui::BeginDisabled(!showUniverse);
		UniverseRenderer& universe = *universeRenderer;
		UI::ToggleRow("Stars", &universe.showStars);
		UI::ToggleRow("Milky Way", &universe.showMilkyWay);
		UI::ToggleRow("Galaxies", &universe.showGalaxies);
		UI::ToggleRow("Nebulae", &universe.showNebulae);
		UI::ToggleRow("Star clusters", &universe.showClusters,
					  "Open clusters (Gaia DR3, Hunt & Reffert 2023) and globular "
					  "clusters (Harris 2010). Fly close to a globular cluster to see "
					  "its stars around you.");
		UI::ToggleRow("Neutron stars", &universe.showNeutronStars);
		UI::ToggleRow("Black holes", &universe.showBlackHoles);
		UI::ToggleRow("Exoplanets", &universe.showExoplanets,
					  "The known planets of other stars (NASA Exoplanet Archive), on "
					  "their orbits as you near their stars: find a star by name "
					  "(such as TRAPPIST-1) and go to it. How they look is an "
					  "artist's impression from their sizes and temperatures.");
		ImGui::EndDisabled();
	}
}
