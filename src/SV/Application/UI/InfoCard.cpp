// The info card: what is known of the selected body or landmark, with buttons to go to it
#include "SV/Application/Application.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include <glm/gtx/norm.hpp>
#include <imgui.h>

#include "Dahlia/Maths/Maths.h"
#include "SV/Application/ApplicationInternal.hpp"
#include "SV/UI/Icons.hpp"
#include "SV/UI/Theme.hpp"
#include "SV/UI/Widgets.hpp"
#include "SV/Universe/Comet.hpp"
#include "SV/Universe/Exoplanets.hpp"
#include "SV/Universe/MoonData.hpp"
#include "SV/Universe/Moon.hpp"
#include "SV/Universe/OrbitLines.hpp"
#include "SV/Universe/PlanetarySystem.hpp"
#include "SV/Universe/SolarSystem.hpp"
#include "SV/Universe/Star.hpp"

namespace SV
{
	namespace
	{
		// The info card's width (in font sizes), and the rows of its table shown until
		// it is expanded
		constexpr float INFO_CARD_WIDTH = 21.0f;
		constexpr int INFO_ROWS_COLLAPSED = 6;

		// A time (s) in hours, days or years
		std::string FormatDuration(const double seconds)
		{
			const double hours = seconds / 3600.0, days = hours / 24.0;
			char text[64];
			if (hours < 48.0)
				std::snprintf(text, sizeof(text), "%.4g hours", hours);
			else if (days < 1000.0)
				std::snprintf(text, sizeof(text), "%.4g days", days);
			else
				std::snprintf(text, sizeof(text), "%.4g years", days / 365.25);
			return text;
		}

		// A mass (kg), and in Earth's or the Sun's
		std::string FormatMass(const double kg)
		{
			constexpr double EARTH = 5.9722e24, SUN = 1.98847e30;
			char text[80];
			if (kg >= 0.01 * SUN)
				std::snprintf(text, sizeof(text), "%.3g kg (%.3g solar masses)", kg,
							  kg / SUN);
			else if (kg >= 1e-4 * EARTH)
				std::snprintf(text, sizeof(text), "%.4g kg (%.3g Earth masses)", kg,
							  kg / EARTH);
			else
				std::snprintf(text, sizeof(text), "%.3g kg", kg);
			return text;
		}

		std::string Format(const char* format, const double value)
		{
			char text[64];
			std::snprintf(text, sizeof(text), format, value);
			return text;
		}

		// The icon for a kind of landmark
		const char* GetLandmarkIcon(const CatalogueKind kind)
		{
			switch (kind)
			{
				case CatalogueKind::Star:
					return ICON_STAR;
				case CatalogueKind::Galaxy:
					return ICON_SPARKLE;
				case CatalogueKind::OpenCluster:
				case CatalogueKind::GlobularCluster:
					return ICON_CONSTELLATIONS;
				case CatalogueKind::PlanetaryNebula:
				case CatalogueKind::HIIRegion:
				case CatalogueKind::SupernovaRemnant:
					return ICON_FLAME;
				case CatalogueKind::PlanetarySystem:
					return ICON_ORBIT;
				default:
					return ICON_ATOM;
			}
		}
	} // namespace

	std::string FormatLength(const double units)
	{
		const double km = units * Universe::KM_PER_UNIT;
		const double au = units / Universe::AU_IN_UNITS;
		const double parsecs = units / PARSEC_IN_UNITS;
		char text[64];
		if (km < 1e4)
			std::snprintf(text, sizeof(text), "%.4g km", km);
		else if (km < 1e6)
			std::snprintf(text, sizeof(text), "%.0f km", km);
		else if (au < 5000.0)
			std::snprintf(text, sizeof(text), "%.4g AU (%.4g million km)", au,
						  km / 1e6);
		else if (parsecs < 1e3)
			std::snprintf(text, sizeof(text), "%.4g light years (%.3g pc)",
						  parsecs * 3.26156, parsecs);
		else if (parsecs < 1e6)
			std::snprintf(text, sizeof(text), "%.4g thousand light years (%.3g kpc)",
						  parsecs * 3.26156e-3, parsecs / 1e3);
		else
			std::snprintf(text, sizeof(text), "%.4g million light years (%.4g Mpc)",
						  parsecs * 3.26156e-6, parsecs / 1e6);
		return text;
	}

	const char* GetBodyIcon(const CelestrialBodyType type)
	{
		return type == CelestrialBodyType::Star         ? ICON_SUN
			   : type == CelestrialBodyType::Moon       ? ICON_MOON
			   : type == CelestrialBodyType::Comet      ? ICON_COMET
			   : type == CelestrialBodyType::Spacecraft ? ICON_ROCKET
			   : type == CelestrialBodyType::Satellite  ? ICON_SATELLITE
														: ICON_EARTH;
	}

	void Application::SelectBody(const size_t index)
	{
		if (infoBody != index)
			infoExpanded = false;
		infoBody = index;
		infoLandmark.reset();
	}

	void Application::SelectLandmark(const size_t index)
	{
		if (infoLandmark != index)
			infoExpanded = false;
		infoLandmark = index;
		infoBody.reset();
	}

	void Application::GoToBody(const size_t index)
	{
		if (sceneMode != SceneMode::SolarSystem)
			SetSceneMode(SceneMode::SolarSystem);
		const NamedBody& namedBody = namedBodies[index];
		// A spacecraft is too small to see: far enough to see its path
		const CelestrialBodyType type = namedBody.body->GetType();
		MoveTo(namedBody.body,
			   type == CelestrialBodyType::Spacecraft  ? (float)SPACECRAFT_GO_TO_ZOOM
			   : type == CelestrialBodyType::Satellite ? (float)SATELLITE_GO_TO_ZOOM
													   : GO_TO_ZOOM * GetOuterRadius(*namedBody.body));
		SelectBody(index);
	}

	void Application::GoToLandmark(const size_t index)
	{
		if (catalogue == nullptr || index >= catalogue->landmarks.size())
			return;
		if (sceneMode != SceneMode::SolarSystem)
			SetSceneMode(SceneMode::SolarSystem);
		GoToLandmark(catalogue->landmarks[index]);
		SelectLandmark(index);
	}

	void Application::GoToOverview()
	{
		if (sceneMode != SceneMode::SolarSystem)
			SetSceneMode(SceneMode::SolarSystem);
		MoveTo(lightSource, (float)OVERVIEW_ZOOM);
	}

	std::string Application::GetBodyKind(const NamedBody& namedBody)
	{
		const CelestrialBodyType type = namedBody.body->GetType();
		return type == CelestrialBodyType::Star         ? "Star"
			   : type == CelestrialBodyType::Comet      ? "Comet"
			   : type == CelestrialBodyType::Spacecraft ? "Spacecraft"
			   : type == CelestrialBodyType::Satellite  ? "Earth satellite"
			   : type == CelestrialBodyType::Moon       ? "Moon of " + namedBody.parent
			   : IsDwarfPlanet(namedBody.name)          ? "Dwarf planet"
														: "Planet";
	}

	void Application::InfoRow(const char* label, const std::string& value)
	{
		infoRows++;
		if (!infoExpanded && infoRows > INFO_ROWS_COLLAPSED)
		{
			infoRowsHidden++;
			return;
		}
		ImGui::TableNextRow();
		ImGui::TableSetColumnIndex(0);
		ImGui::TextDisabled("%s", label);
		ImGui::TableSetColumnIndex(1);
		ImGui::TextWrapped("%s", value.c_str());
	}

	void Application::RenderInfoCard()
	{
		const bool hasBody = infoBody && *infoBody < namedBodies.size();
		const bool hasLandmark = infoLandmark && catalogue != nullptr &&
								 *infoLandmark < catalogue->landmarks.size();
		if ((!hasBody && !hasLandmark) || sceneMode != SceneMode::SolarSystem)
		{
			infoCardAlpha = 0.0f;
			return;
		}
		infoCardAlpha = UI::Approach(infoCardAlpha, 1.0f);

		// Under the top bar on the right (beside the settings drawer if it is open)
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		const ImGuiStyle& style = ImGui::GetStyle();
		const float margin = GetHudMargin();
		const float width = INFO_CARD_WIDTH * ImGui::GetFontSize();
		const float top =
			2.0f * margin + ImGui::GetFrameHeight() + 2.0f * style.WindowPadding.y;
		const float drawer = settingsSlide * (SETTINGS_DRAWER_WIDTH *
												  ImGui::GetFontSize() +
											  margin);
		const float bottom = viewport->WorkSize.y - 3.0f * ImGui::GetFrameHeight() -
							 4.0f * margin;
		ImGui::SetNextWindowSizeConstraints(
			ImVec2(width, 0.0f), ImVec2(width, std::max(bottom - top, width * 0.5f)));
		// (Slides in from the right as it appears)
		const float slide = (1.0f - infoCardAlpha) * 2.0f * margin;
		if (!UI::BeginHud("##InfoCard",
						  ImVec2(viewport->WorkSize.x - margin - drawer + slide, top),
						  ImVec2(1.0f, 0.0f), infoCardAlpha * hudAlpha, 0,
						  ImGuiWindowFlags_NoScrollbar))
		{
			UI::EndHud();
			return;
		}

		// Its name and kind, with a button to close the card
		const char* icon = nullptr;
		std::string name, kind;
		if (hasBody)
		{
			const NamedBody& namedBody = namedBodies[*infoBody];
			icon = GetBodyIcon(namedBody.body->GetType());
			name = namedBody.name;
			kind = GetBodyKind(namedBody);
		}
		else
		{
			const CatalogueLandmark& landmark = catalogue->landmarks[*infoLandmark];
			icon = GetLandmarkIcon(landmark.kind);
			name = landmark.name;
			kind = GetCatalogueKindName(landmark.kind);
		}
		ImGui::PushStyleColor(ImGuiCol_Text, UI::Colours::ACCENT);
		UI::PushSemiBold(UI::HEADING_FONT_SIZE);
		ImGui::TextUnformatted(icon);
		ImGui::PopStyleColor();
		ImGui::SameLine();
		ImGui::PushTextWrapPos(ImGui::GetContentRegionMax().x -
							   ImGui::GetFrameHeight() - style.ItemSpacing.x);
		ImGui::TextUnformatted(name.c_str());
		ImGui::PopTextWrapPos();
		UI::PopFont();
		ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::GetFrameHeight());
		if (UI::IconButton(ICON_CLOSE, "Close (Esc)"))
		{
			infoBody.reset();
			infoLandmark.reset();
		}
		ImGui::TextDisabled("%s", kind.c_str());

		// Going to it, and keeping the view
		const sRef<CelestrialBody> body =
			hasBody ? namedBodies[*infoBody].body : nullptr;
		const bool following =
			hasBody && (followBody == body || (isTravelling && travelBody == body));
		if (following)
		{
			ImGui::BeginDisabled();
			UI::PillButton(ICON_FOLLOW, isTravelling ? "Going there" : "Following");
			ImGui::EndDisabled();
		}
		else if (UI::PillButton(ICON_GO_TO, "Go to", true))
		{
			if (hasBody)
				GoToBody(*infoBody);
			else
				GoToLandmark(*infoLandmark);
		}
		ImGui::SetItemTooltip(hasBody ? "Fly to it, then follow it as it moves"
									  : "Fly to it");
		if (hasBody)
		{
			ImGui::SameLine();
			if (UI::PillButton(ICON_BOOKMARK_PLUS, "Bookmark"))
				AddBookmark(name);
			ImGui::SetItemTooltip("Save this view (where the camera is, how it is "
								  "turned and the date) to come back to");
		}
		ImGui::Spacing();

		// Its table, in a region that scrolls if it is too tall for the window
		ImGui::BeginChild("##InfoBody", ImVec2(0.0f, 0.0f),
						  ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_NavFlattened,
						  ImGuiWindowFlags_NoBackground);
		infoRows = 0;
		infoRowsHidden = 0;
		if (hasBody)
			RenderBodyInfo(namedBodies[*infoBody]);
		else
			RenderLandmarkInfo(catalogue->landmarks[*infoLandmark]);
		ImGui::EndChild();
		UI::EndHud();
	}

	void Application::RenderBodyInfo(const NamedBody& namedBody)
	{
		using SV::Maths::Gravity::G;
		const CelestrialBody& body = *namedBody.body;
		const CelestrialBodyType type = body.GetType();
		if (type == CelestrialBodyType::Spacecraft)
		{
			RenderSpacecraftInfo(static_cast<const Spacecraft&>(body));
			return;
		}
		if (type == CelestrialBodyType::Satellite)
		{
			RenderSatelliteInfo(static_cast<const Satellite&>(body));
			return;
		}
		if (type == CelestrialBodyType::Comet)
			UI::Hint(static_cast<const Comet&>(body).GetData().description);

		if (ImGui::BeginTable("Info", 2, ImGuiTableFlags_SizingStretchProp))
		{
			const double mass = body.GetMass();
			const double radiusKm = body.GetScale().x * Universe::KM_PER_UNIT;
			// Its mean radius: a spheroid's volume is that of a sphere of this radius
			double meanRadiusKm = radiusKm;
			if (type != CelestrialBodyType::Star)
				meanRadiusKm *=
					std::cbrt((double)static_cast<const Planet&>(body).GetPolarRatio());
			const double meanRadius = meanRadiusKm * 1000.0;
			const glm::dvec3 eye =
				cameraOrigin + glm::dvec3(camera.GetActualPosition());

			// The most useful first: those after INFO_ROWS_COLLAPSED show once the card
			// is expanded
			if (namedBody.body != lightSource)
				InfoRow("From the Sun",
						FormatLength(glm::distance(body.GetPosition(),
												   lightSource->GetPosition())));
			InfoRow("From the camera",
					FormatLength(std::max(glm::distance(body.GetPosition(), eye) -
											  body.GetScale().x,
										  0.0)) +
						" (to its surface)");
			InfoRow(type == CelestrialBodyType::Comet ? "Nucleus radius"
													  : "Equatorial radius",
					Format("%.5g km", radiusKm) +
						(type == CelestrialBodyType::Moon &&
								 static_cast<const Moon&>(body).GetData().radiusEstimated
							 ? " (estimated from its brightness)"
							 : ""));
			InfoRow("Mass", FormatMass(mass));

			// Its orbit, about the Sun or its planet
			std::optional<OrbitEllipse> orbit;
			std::optional<double> orbitalSpeed;
			if (type == CelestrialBodyType::Moon)
			{
				const auto& moon = static_cast<const Moon&>(body);
				const Universe::MoonData& data = moon.GetData();
				const double days = solarSystem->GetTime();
				const double step =
					360.0 / std::max(std::abs(data.meanLongitudeRate), 1e-9) / 2000.0;
				const glm::dvec3 velocity = (moon.GetOrbitOffset(days + step) -
											 moon.GetOrbitOffset(days - step)) /
											(2.0 * step) * Universe::METRES_PER_UNIT /
											SECONDS_PER_DAY;
				double planetMass = 0.0;
				for (const NamedBody& other : namedBodies)
				{
					if (other.parent.empty() && other.name == namedBody.parent)
						planetMass = other.body->GetMass();
				}
				orbit = OsculatingEllipse(moon.GetOrbitOffset(days), velocity,
										  G * (planetMass + mass));
				if (orbit)
					orbitalSpeed = glm::length(velocity);
			}
			else if (namedBody.body != lightSource)
			{
				const glm::dvec3 velocity =
					body.GetVelocity() - lightSource->GetVelocity();
				orbit = OsculatingEllipse(
					body.GetBarycentre() - lightSource->GetBarycentre(), velocity,
					G * (lightSource->GetMass() + body.GetSystemMass()));
				if (orbit)
					orbitalSpeed = glm::length(velocity);
			}
			if (orbit)
				InfoRow("Orbital period", FormatDuration(orbit->period));
			if (type == CelestrialBodyType::Comet)
			{
				const auto& comet = static_cast<const Comet&>(body);
				InfoRow("Activity", comet.GetActivity() < 0.01f
										? std::string("None (too far from the Sun)")
										: Format("%.2f", comet.GetActivity()));
				InfoRow("Next perihelion",
						FormatDate(comet.GetPerihelion(solarSystem->GetTime(), true)));
			}
			if (const Universe::BodyFacts* facts =
					Universe::GetBodyFacts(namedBody.name))
			{
				if (std::isfinite(facts->meanTemperature))
					InfoRow(type == CelestrialBodyType::Star ? "Surface temperature"
															 : "Mean temperature",
							Format("%.0f K", facts->meanTemperature) +
								Format(" (%.0f C)", facts->meanTemperature - 273.15));
				if (std::isfinite(facts->rotationHours))
					InfoRow("Rotation period",
							FormatDuration(std::abs(facts->rotationHours) * 3600.0) +
								(facts->rotationHours < 0.0 ? " (retrograde)" : ""));
				if (std::isfinite(facts->axialTilt))
					InfoRow("Axial tilt", Format("%.4g degrees", facts->axialTilt));
			}
			InfoRow("Mean density",
					Format("%.3g g/cm3", mass / (4.0 / 3.0 * 3.14159265358979 * meanRadius * meanRadius * meanRadius) /
											 1000.0));
			InfoRow("Surface gravity",
					Format("%.3g m/s2", G * mass / (meanRadius * meanRadius)));
			InfoRow("Escape velocity",
					Format("%.3g km/s",
						   std::sqrt(2.0 * G * mass / meanRadius) / 1000.0));
			if (orbitalSpeed)
				InfoRow("Orbital speed", Format("%.4g km/s", *orbitalSpeed / 1000.0));
			if (orbit)
			{
				InfoRow("Semi-major axis", FormatLength(orbit->semiMajorAxis));
				InfoRow("Eccentricity", Format("%.4f", orbit->eccentricity));
			}
			if (type == CelestrialBodyType::Moon)
			{
				const Universe::MoonData& data =
					static_cast<const Moon&>(body).GetData();
				InfoRow("Inclination", Format("%.3g degrees", data.inclination));
				InfoRow("Geometric albedo", Format("%.2f", data.albedo));
				InfoRow("Kind",
						std::string(data.regular ? "Regular" : "Irregular (captured)") +
							(data.synchronous ? ", keeps one face to its planet" : ""));
			}
			if (type == CelestrialBodyType::Comet)
			{
				const auto& comet = static_cast<const Comet&>(body);
				InfoRow("Perihelion",
						Format("%.4g AU", comet.GetData().perihelionDistance));
				InfoRow("Period", Format("%.3g years", comet.GetPeriod() / 365.25));
			}
			ImGui::EndTable();
		}
		if (infoRowsHidden > 0 || infoExpanded)
		{
			const std::string more =
				infoExpanded ? std::string(ICON_CHEVRON_UP "  Fewer details")
							 : std::string(ICON_CHEVRON_DOWN "  ") +
								   std::to_string(infoRowsHidden) + " more details";
			ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
			ImGui::PushStyleColor(ImGuiCol_Text, UI::Colours::ACCENT);
			if (ImGui::SmallButton(more.c_str()))
				infoExpanded = !infoExpanded;
			ImGui::PopStyleColor(2);
		}

		if (type == CelestrialBodyType::Comet)
		{
			// A comet only has its tails near the Sun: go to when it is nearest
			const auto& comet = static_cast<const Comet&>(body);
			const double days = solarSystem->GetTime();
			// (Only within the dates the solar system is computed for)
			const double previous = comet.GetPerihelion(days, false);
			const double next = comet.GetPerihelion(days, true);
			UI::SectionLabel("CLOSEST TO THE SUN");
			ImGui::BeginDisabled(previous < Universe::FIRST_VALID_DAY);
			if (UI::PillButton(ICON_REWIND, "Previous"))
				SetDate(previous);
			ImGui::EndDisabled();
			ImGui::SetItemTooltip(
				"Go to the comet's last closest pass of the Sun before this date "
				"(%s), when its coma and tails are at their largest",
				FormatDate(previous).c_str());
			ImGui::SameLine();
			ImGui::BeginDisabled(next > Universe::LAST_VALID_DAY);
			if (UI::PillButton(ICON_FAST_FORWARD, "Next"))
				SetDate(next);
			ImGui::EndDisabled();
			ImGui::SetItemTooltip(
				"Go to the comet's next closest pass of the Sun after this date (%s), "
				"when its coma and tails are at their largest",
				FormatDate(next).c_str());
		}
	}

	void Application::RenderLandmarkInfo(const CatalogueLandmark& landmark)
	{
		UI::Hint(landmark.description.c_str());
		if (ImGui::BeginTable("Info", 2, ImGuiTableFlags_SizingStretchProp))
		{
			const double fromSun = glm::length(landmark.position); // pc
			const double fromCamera =
				glm::distance(landmark.position, universeView.camera);
			InfoRow("From the Sun", FormatLength(fromSun * PARSEC_IN_UNITS));
			InfoRow("From the camera", FormatLength(fromCamera * PARSEC_IN_UNITS));
			if (landmark.radius > 0.0f)
				InfoRow("Radius", FormatLength(landmark.radius * PARSEC_IN_UNITS));
			if (landmark.temperature > 0.0f)
				InfoRow("Surface temperature", Format("%.0f K", landmark.temperature));
			if (landmark.luminosity > 0.0f)
			{
				const bool galaxy = landmark.kind == CatalogueKind::Galaxy;
				InfoRow(galaxy ? "Luminosity (blue)" : "Luminosity (visual)",
						Format("%.3g Suns", landmark.luminosity));
				// Its apparent magnitude from the camera (V band; galaxies' from B)
				const double absolute =
					4.83 - 2.5 * std::log10((double)landmark.luminosity);
				const double apparent =
					absolute + 5.0 * std::log10(std::max(fromCamera, 1e-9) / 10.0);
				InfoRow("Apparent magnitude", Format("%.1f (from the camera)", apparent));
			}
			ImGui::EndTable();
		}

		// A planetary system's planets: what is measured, and what was assumed
		const ExoplanetRenderer* exoplanets =
			universeRenderer != nullptr ? universeRenderer->GetExoplanets() : nullptr;
		const PlanetarySystemEntry* system =
			landmark.kind == CatalogueKind::PlanetarySystem && exoplanets != nullptr
				? exoplanets->Find(landmark.name)
				: nullptr;
		if (system == nullptr)
			return;
		UI::SectionLabel("ITS STAR");
		ImGui::TextDisabled("%.0f K, %.3g solar radii, %.3g solar masses",
							system->starTemperature, system->starRadius,
							system->starMass);
		UI::SectionLabel("ITS PLANETS");
		if (!ImGui::BeginTable("Planets", 6,
							   ImGuiTableFlags_SizingFixedFit |
								   ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollX,
							   ImVec2(0.0f, ImGui::GetTextLineHeightWithSpacing() *
												((float)system->planets.size() + 2.5f))))
			return;
		for (const char* heading : { "Planet", "Orbit (AU)", "Period",
									 "Radius (Earths)", "Mass (Earths)", "Temperature" })
			ImGui::TableSetupColumn(heading);
		ImGui::TableHeadersRow();
		bool anyAssumed = false;
		for (const Exoplanet& planet : system->planets)
		{
			ImGui::TableNextRow();
			auto Cell = [](const int column, const std::string& text,
						   const bool assumed)
			{
				ImGui::TableSetColumnIndex(column);
				if (assumed)
					ImGui::TextDisabled("%s*", text.c_str());
				else
					ImGui::TextUnformatted(text.c_str());
			};
			std::string planetName = planet.name;
			if (planetName.rfind(system->host + " ", 0) == 0)
				planetName = planetName.substr(system->host.size() + 1);
			Cell(0, planetName, false);
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip(
					"%s\nFound %d by %s\nEccentricity %.3f%s\nInclination %.1f "
					"degrees%s",
					planet.name.c_str(), planet.discoveryYear,
					planet.discoveryMethod.c_str(), planet.eccentricity,
					planet.assumedEccentricity ? " (assumed)" : "", planet.inclination,
					planet.assumedInclination ? " (assumed: random)" : "");
			Cell(1, Format("%.4g", planet.semiMajorAxis), planet.assumedOrbit);
			Cell(2, FormatDuration(planet.period * 86400.0), planet.assumedOrbit);
			Cell(3, Format("%.3g", planet.radius), planet.assumedRadius);
			Cell(4, planet.mass > 0.0f ? Format("%.3g", planet.mass) : "?", false);
			Cell(5, Format("%.0f K", planet.temperature), planet.assumedTemperature);
			anyAssumed |= planet.assumedOrbit || planet.assumedRadius ||
						  planet.assumedTemperature;
		}
		ImGui::EndTable();
		if (anyAssumed)
			UI::Hint("* Not measured: estimated (radii from masses, temperatures from "
					 "the star's light)");
		UI::Hint("How the planets look is an artist's impression from their sizes "
				 "and temperatures.");
	}
	void Application::RenderSpacecraftInfo(const Spacecraft& craft)
	{
		UI::Hint(craft.GetData().description);
		const double days = solarSystem->GetTime();
		if (ImGui::BeginTable("Info", 2, ImGuiTableFlags_SizingStretchProp))
		{
			if (!craft.IsActive())
				InfoRow("Now", days < craft.GetFirstDay() ? "Not yet launched"
														  : "Beyond its known path");
			InfoRow("From the Sun", FormatLength(glm::distance(craft.GetPosition(),
															   lightSource->GetPosition())));
			for (const NamedBody& namedBody : namedBodies)
			{
				if (namedBody.name == "Earth")
					InfoRow("From Earth", FormatLength(glm::distance(craft.GetPosition(),
																	 namedBody.body->GetPosition())));
			}
			InfoRow("Speed (from the Sun)",
					Format("%.4g km/s", glm::length(craft.GetHeliocentricVelocity()) / 1000.0));
			// How long its signals take to reach Earth (at the speed of light)
			for (const NamedBody& namedBody : namedBodies)
			{
				if (namedBody.name == "Earth")
					InfoRow("Light time from Earth",
							FormatDuration(glm::distance(craft.GetPosition(),
														 namedBody.body->GetPosition()) *
										   Universe::METRES_PER_UNIT / 299792458.0));
			}
			InfoRow("Launched", FormatDate(craft.GetFirstDay()).substr(0, 10));
			InfoRow("Mass at launch", Format("%.0f kg", craft.GetData().massKg));
			InfoRow("Size", Format("%.3g m across", craft.GetData().sizeMetres));
			InfoRow("Path known until", FormatDate(craft.GetLastDay()).substr(0, 10));
			ImGui::EndTable();
		}
		// Its launch, and today
		UI::SectionLabel("ITS JOURNEY");
		if (UI::PillButton(ICON_ROCKET, "Launch"))
			SetDate(craft.GetFirstDay() + 1.0);
		ImGui::SetItemTooltip("Go to just after its launch (%s)",
							  FormatDate(craft.GetFirstDay()).c_str());
		ImGui::SameLine();
		if (UI::PillButton(ICON_CLOCK, "Now"))
			SetDate(Universe::DaysSinceJ2000Now());
	}

	void Application::RenderSatelliteInfo(const Satellite& satellite)
	{
		const Universe::TwoLineElements& elements = satellite.GetElements();
		const double days = solarSystem->GetTime();
		if (ImGui::BeginTable("Info", 2, ImGuiTableFlags_SizingStretchProp))
		{
			if (!satellite.IsActive())
				InfoRow("Now", std::abs(days - elements.epoch) > SATELLITE_VALID_DAYS
								   ? "Too far from when its orbit was measured"
								   : "Its orbit has decayed");
			else
			{
				InfoRow("Height", Format("%.0f km", satellite.GetAltitude()));
				InfoRow("Speed", Format("%.2f km/s", glm::length(satellite.GetEarthVelocity()) / 1000.0));
			}
			const double period = satellite.GetModel().GetPeriod();
			InfoRow("Orbit", Format("%.0f minutes", period));
			InfoRow("Inclination", Format("%.1f\xc2\xb0", glm::degrees(elements.inclination)));
			InfoRow("Turns a day", Format("%.2f", elements.meanMotion));
			InfoRow("NORAD number", std::to_string(elements.catalogueNumber));
			InfoRow("Orbit measured", FormatDate(elements.epoch).substr(0, 16));
			ImGui::EndTable();
		}
		UI::Hint("Placed by SGP4 from its two-line elements (CelesTrak), which drift from "
				 "where it is by a kilometre or more a day: refresh them with "
				 "download_catalogues.py --satellites.");
		if (std::abs(days - elements.epoch) > 1.0 && UI::PillButton(ICON_CLOCK, "When measured"))
			SetDate(elements.epoch);
	}
} // namespace SV
