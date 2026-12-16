// The tonight tab: what can be seen from a place on Earth on the night of the simulation's date (the
// Moon, the planets, the brightest stars and the space stations' passes), with when each rises, is
// best seen and sets, in this computer's time zone
#include "SV/Application/Application.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <ctime>
#include <string>

#include <imgui.h>

#include "SV/Application/ApplicationInternal.hpp"
#include "SV/UI/Icons.hpp"
#include "SV/UI/Theme.hpp"
#include "SV/UI/Widgets.hpp"
#include "SV/Universe/Coordinates.hpp"
#include "SV/Universe/PlanetarySystem.hpp"
#include "SV/Universe/Satellite.hpp"
#include "SV/Universe/Sgp4.hpp"

namespace SV
{
	namespace
	{
		struct City
		{
			const char* name;
			double latitude, longitude;
		};
		constexpr std::array CITIES{
			City{ "London", 51.4779, -0.0015 },
			City{ "Edinburgh", 55.9533, -3.1883 },
			City{ "Dublin", 53.3498, -6.2603 },
			City{ "Paris", 48.8566, 2.3522 },
			City{ "Madrid", 40.4168, -3.7038 },
			City{ "Rome", 41.9028, 12.4964 },
			City{ "Berlin", 52.5200, 13.4050 },
			City{ "Stockholm", 59.3293, 18.0686 },
			City{ "Reykjavik", 64.1466, -21.9426 },
			City{ "Moscow", 55.7558, 37.6173 },
			City{ "Cairo", 30.0444, 31.2357 },
			City{ "Nairobi", -1.2921, 36.8219 },
			City{ "Cape Town", -33.9249, 18.4241 },
			City{ "Dubai", 25.2048, 55.2708 },
			City{ "Delhi", 28.6139, 77.2090 },
			City{ "Mumbai", 19.0760, 72.8777 },
			City{ "Singapore", 1.3521, 103.8198 },
			City{ "Hong Kong", 22.3193, 114.1694 },
			City{ "Beijing", 39.9042, 116.4074 },
			City{ "Tokyo", 35.6762, 139.6503 },
			City{ "Sydney", -33.8688, 151.2093 },
			City{ "Melbourne", -37.8136, 144.9631 },
			City{ "Auckland", -36.8509, 174.7645 },
			City{ "Honolulu", 21.3069, -157.8583 },
			City{ "Anchorage", 61.2181, -149.9003 },
			City{ "Los Angeles", 34.0522, -118.2437 },
			City{ "Denver", 39.7392, -104.9903 },
			City{ "Chicago", 41.8781, -87.6298 },
			City{ "Toronto", 43.6532, -79.3832 },
			City{ "New York", 40.7128, -74.0060 },
			City{ "Mexico City", 19.4326, -99.1332 },
			City{ "Bogota", 4.7110, -74.0721 },
			City{ "Lima", -12.0464, -77.0428 },
			City{ "Sao Paulo", -23.5505, -46.6333 },
			City{ "Buenos Aires", -34.6037, -58.3816 },
			City{ "Santiago", -33.4489, -70.6693 },
		};
		constexpr const char* CUSTOM_PLACE = "Custom place";

		// The brightest stars listed (apparent magnitude), how high something must be to count as up in
		// the dark (degrees), and how often the dark is sampled for when it is highest (days)
		constexpr double BRIGHT_STAR_MAGNITUDE = 1.5;
		constexpr double UP_ALTITUDE = 5.0;
		constexpr double DARK_SAMPLE_DAYS = 5.0 / 1440.0;
		// The satellites whose passes are listed: the space stations and Hubble (by the start of their
		// names in CelesTrak's files)
		constexpr std::array PASS_SATELLITES{ "ISS (ZARYA)", "CSS (TIANHE)", "HST" };
		// Unix time at J2000.0 (2000-01-01 12:00 UTC)
		constexpr double UNIX_AT_J2000 = 946728000.0;

		std::tm LocalTime(const double days)
		{
			const std::time_t time = (std::time_t)std::llround(days * SECONDS_PER_DAY + UNIX_AT_J2000);
			std::tm local{};
#ifdef _WIN32
			localtime_s(&local, &time);
#else
			localtime_r(&time, &local);
#endif
			return local;
		}

		std::string FormatLocal(const double days, const char* format)
		{
			const std::tm local = LocalTime(days);
			char text[64];
			return std::strftime(text, sizeof(text), format, &local) > 0 ? text : "";
		}

		std::string FormatTime(const std::optional<double>& days)
		{
			return days ? FormatLocal(*days + 30.0 / SECONDS_PER_DAY, "%H:%M") : "-";
		}

		const char* CompassPoint(const double azimuth)
		{
			static const char* const POINTS[16] = { "N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE",
													"S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW" };
			return POINTS[(int)std::floor(std::fmod(azimuth + 11.25 + 360.0, 360.0) / 22.5) % 16];
		}

		// What the worker thread is given: each thing to list, and the satellites' orbits
		struct TonightTarget
		{
			std::string name;
			size_t body = SIZE_MAX, landmark = SIZE_MAX;
			Universe::SkyTrack track;
			double magnitude = NAN; // NaN: from GetApparentMagnitude by name
		};
		struct TonightSatellite
		{
			std::string name;
			size_t body = SIZE_MAX;
			Universe::Sgp4 model;
		};
	}

	void Application::RenderTonightPlace()
	{
		const float fontSize = ImGui::GetFontSize();
		ImGui::SetNextItemWidth(12.0f * fontSize);
		if (ImGui::BeginCombo("##Place", (std::string(ICON_PLACE "  ") + observerName).c_str()))
		{
			for (const City& city : CITIES)
			{
				if (ImGui::Selectable(city.name, observerName == city.name))
				{
					observerName = city.name;
					observer = { city.latitude, city.longitude, 0.0 };
				}
			}
			ImGui::EndCombo();
		}
		ImGui::SetItemTooltip("Where the sky is seen from");
		// Or anywhere, by latitude and longitude
		auto Coordinate = [&](const char* id, double* value, const double limit, const char* format, const char* tooltip)
		{
			ImGui::SameLine();
			ImGui::SetNextItemWidth(6.0f * fontSize);
			const double lower = -limit, upper = limit;
			if (ImGui::DragScalar(id, ImGuiDataType_Double, value, 0.05f, &lower, &upper, format,
								  ImGuiSliderFlags_AlwaysClamp))
				observerName = CUSTOM_PLACE;
			ImGui::SetItemTooltip("%s (drag, or double-click to type)", tooltip);
		};
		Coordinate("##Latitude", &observer.latitude, 90.0, "%.2f\xc2\xb0 lat", "Latitude: north positive");
		Coordinate("##Longitude", &observer.longitude, 180.0, "%.2f\xc2\xb0 lon", "Longitude: east positive");
	}

	void Application::RenderTonight()
	{
		RenderTonightPlace();

		// (Re)work out the night once it or the place has changed
		const double now = solarSystem->GetTime();
		if (pendingTonight.valid() &&
			pendingTonight.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
			tonight = pendingTonight.get();
		const double offset = observer.longitude / 360.0;
		const double nightFrom = std::floor(now + offset) - offset;
		const bool current = tonight && std::abs(tonight->night.from - nightFrom) < 1e-6 &&
							 tonight->observer.latitude == observer.latitude &&
							 tonight->observer.longitude == observer.longitude &&
							 (tonight->withStars || catalogue == nullptr);
		if (!current && !pendingTonight.valid())
		{
			std::vector<TonightTarget> targets;
			std::vector<TonightSatellite> satellites;
			for (size_t i = 0; i < namedBodies.size(); i++)
			{
				const NamedBody& named = namedBodies[i];
				if (named.name == "Moon" || (named.parent.empty() && named.body->GetType() == CelestrialBodyType::Planet &&
											 named.name != "Earth" && !IsDwarfPlanet(named.name)))
				{
					std::optional<Universe::SkyTrack> track =
						named.name == "Moon" ? Universe::GetMoonTrack() : Universe::GetPlanetTrack(named.name);
					if (track)
						targets.push_back({ named.name, i, SIZE_MAX, std::move(*track) });
				}
				if (named.body->GetType() == CelestrialBodyType::Satellite &&
					std::find(PASS_SATELLITES.begin(), PASS_SATELLITES.end(), named.name) != PASS_SATELLITES.end())
				{
					const auto& satellite = static_cast<const Satellite&>(*named.body);
					if (std::abs(nightFrom - satellite.GetElements().epoch) < SATELLITE_VALID_DAYS)
						satellites.push_back({ named.name, i, satellite.GetModel() });
				}
			}
			// The brightest stars, by their brightness from their luminosity and distance
			if (catalogue != nullptr)
			{
				for (size_t i = 0; i < catalogue->landmarks.size(); i++)
				{
					const CatalogueLandmark& landmark = catalogue->landmarks[i];
					const double distance = glm::length(landmark.basePosition);
					if (landmark.kind != CatalogueKind::Star || landmark.luminosity <= 0.0f || distance <= 0.0)
						continue;
					const double magnitude = 4.83 - 2.5 * std::log10(landmark.luminosity) + 5.0 * std::log10(distance / 10.0);
					if (magnitude > BRIGHT_STAR_MAGNITUDE)
						continue;
					// Its J2000 right ascension and declination, from its direction (world axes)
					const glm::dvec3 world = landmark.basePosition / distance;
					const glm::dvec3 ecliptic(world.x, -world.z, world.y);
					const double c = std::cos(Universe::OBLIQUITY), s = std::sin(Universe::OBLIQUITY);
					const glm::dvec3 equatorial(ecliptic.x, c * ecliptic.y - s * ecliptic.z, s * ecliptic.y + c * ecliptic.z);
					const double rightAscension = std::atan2(equatorial.y, equatorial.x) / Universe::DEGREES;
					const double declination = std::asin(std::clamp(equatorial.z, -1.0, 1.0)) / Universe::DEGREES;
					targets.push_back({ landmark.name, SIZE_MAX, i, Universe::GetStarTrack(rightAscension, declination), magnitude });
				}
			}

			pendingTonight = std::async(
				std::launch::async,
				[place = observer, nightFrom, targets = std::move(targets), satellites = std::move(satellites),
				 withStars = catalogue != nullptr]
				{
					TonightSky sky;
					sky.withStars = withStars;
					sky.observer = place;
					sky.night = Universe::FindNight(place, nightFrom);
					const Universe::Night& night = sky.night;
					// The dark: from the end of civil twilight to its start (or, in bright nights, sunset to
					// sunrise; in the polar night, all of it)
					double darkFrom = night.from, darkTo = night.from;
					if (night.civilDusk || night.civilDawn)
					{
						darkFrom = night.civilDusk.value_or(night.from);
						darkTo = night.civilDawn.value_or(night.to);
					}
					else if (night.sunset || night.sunrise)
					{
						darkFrom = night.sunset.value_or(night.from);
						darkTo = night.sunrise.value_or(night.to);
					}
					else if (!night.sunUp)
						darkTo = night.to;

					std::vector<TonightRow> up, down;
					for (const TonightTarget& target : targets)
					{
						TonightRow row;
						row.name = target.name;
						row.body = target.body;
						row.landmark = target.landmark;
						row.times = Universe::FindRiseTransitSet(target.track, place, night.from, night.to);
						const double middle = 0.5 * (darkFrom + darkTo);
						row.magnitude = std::isnan(target.magnitude)
											? Universe::GetApparentMagnitude(target.name, middle).value_or(NAN)
											: target.magnitude;
						double bestAltitude = UP_ALTITUDE;
						for (double t = darkFrom; t <= darkTo; t += DARK_SAMPLE_DAYS)
						{
							const Universe::SkyPlace place2 = Universe::GetSkyPlace(place, target.track.position(t), t);
							if (place2.altitude > bestAltitude)
							{
								bestAltitude = place2.altitude;
								row.best = t;
								row.bestAt = place2;
							}
						}
						(row.best ? up : down).push_back(std::move(row));
					}
					auto Brighter = [](const TonightRow& a, const TonightRow& b)
					{
						return a.magnitude < b.magnitude;
					};
					std::stable_sort(up.begin(), up.end(), Brighter);
					std::stable_sort(down.begin(), down.end(), Brighter);
					sky.rows = std::move(up);
					sky.rows.insert(sky.rows.end(), std::make_move_iterator(down.begin()), std::make_move_iterator(down.end()));

					for (const TonightSatellite& satellite : satellites)
					{
						for (const Universe::SatellitePass& pass :
							 Universe::FindSatellitePasses(satellite.model, place, night.from, night.to))
						{
							if (pass.visible)
								sky.passes.push_back({ satellite.name, satellite.body, pass });
						}
					}
					std::sort(sky.passes.begin(), sky.passes.end(), [](const TonightPass& a, const TonightPass& b)
							  { return a.pass.rise < b.pass.rise; });
					return sky;
				});
		}

		if (!tonight)
		{
			ImGui::TextDisabled(ICON_LOADING "  Working out the night...");
			return;
		}
		const TonightSky& sky = *tonight;
		const Universe::Night& night = sky.night;

		// The night, and the Sun
		UI::SectionLabel(("THE NIGHT OF " + FormatLocal(night.from, "%a %e %b %Y")).c_str());
		if (night.sunset || night.sunrise)
		{
			ImGui::Text(ICON_SUN "  Sets %s, rises %s", FormatTime(night.sunset).c_str(), FormatTime(night.sunrise).c_str());
			if (night.astronomicalDusk)
				ImGui::Text(ICON_MOON "  Fully dark %s to %s", FormatTime(night.astronomicalDusk).c_str(),
							FormatTime(night.astronomicalDawn).c_str());
			else if (night.nauticalDusk)
				ImGui::TextDisabled(ICON_MOON "  Never fully dark: twilight all night");
			else
				ImGui::TextDisabled(ICON_MOON "  A bright night: twilight all night");
		}
		else
			ImGui::TextDisabled(night.sunUp ? ICON_SUN "  The midnight sun: the Sun doesn't set"
											: ICON_MOON "  The polar night: the Sun doesn't rise");

		// What is up in the dark, brightest first, then what isn't
		UI::SectionLabel("IN THE SKY");
		const ImGuiTableFlags flags = ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg;
		bool listingDown = false;
		if (ImGui::BeginTable("##Tonight", 5, flags))
		{
			ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 2.2f);
			ImGui::TableSetupColumn("Mag.", ImGuiTableColumnFlags_WidthStretch, 0.7f);
			ImGui::TableSetupColumn("Rises", ImGuiTableColumnFlags_WidthStretch, 0.9f);
			ImGui::TableSetupColumn("Best seen", ImGuiTableColumnFlags_WidthStretch, 2.0f);
			ImGui::TableSetupColumn("Sets", ImGuiTableColumnFlags_WidthStretch, 0.9f);
			ImGui::TableHeadersRow();
			for (size_t i = 0; i < sky.rows.size(); i++)
			{
				const TonightRow& row = sky.rows[i];
				if (!row.best && !listingDown)
				{
					listingDown = true;
					ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
				}
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				ImGui::PushID((int)i);
				const char* icon = row.landmark != SIZE_MAX ? ICON_STAR : row.name == "Moon" ? ICON_MOON
																							 : ICON_GLOBE;
				if (ImGui::Selectable((std::string(icon) + "  " + row.name).c_str(), false, ImGuiSelectableFlags_SpanAllColumns))
				{
					if (row.body != SIZE_MAX)
						GoToBody(row.body);
					else
						GoToLandmark(row.landmark);
				}
				if (ImGui::BeginItemTooltip())
				{
					if (row.times.transit)
						ImGui::Text("Highest at %s, %.0f\xc2\xb0 up in the %s", FormatTime(row.times.transit).c_str(),
									row.times.highest.altitude, CompassPoint(row.times.highest.azimuth));
					if (!row.times.rise && !row.times.set)
						ImGui::TextUnformatted(row.times.alwaysUp ? "Up all day and night" : "Below the horizon all day and night");
					if (!row.best)
						ImGui::TextUnformatted("Not up while it's dark");
					ImGui::TextDisabled("Click to go there");
					ImGui::EndTooltip();
				}
				ImGui::PopID();
				ImGui::TableNextColumn();
				if (!std::isnan(row.magnitude))
					ImGui::Text("%.1f", row.magnitude);
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(FormatTime(row.times.rise).c_str());
				ImGui::TableNextColumn();
				if (row.best)
					ImGui::Text("%s  %.0f\xc2\xb0 %s", FormatTime(row.best).c_str(), row.bestAt.altitude,
								CompassPoint(row.bestAt.azimuth));
				else
					ImGui::TextUnformatted("Not up in the dark");
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(FormatTime(row.times.set).c_str());
			}
			if (listingDown)
				ImGui::PopStyleColor();
			ImGui::EndTable();
		}

		// The space stations' and Hubble's passes that can be seen (sunlit in a dark sky)
		UI::SectionLabel("SATELLITE PASSES");
		if (sky.passes.empty())
			ImGui::TextDisabled(showSatellites ? "None to be seen" : "None to be seen (or the satellites are off)");
		for (size_t i = 0; i < sky.passes.size(); i++)
		{
			const TonightPass& pass = sky.passes[i];
			const Universe::SatellitePass& p = pass.pass;
			ImGui::PushID((int)(sky.rows.size() + i));
			char text[160];
			std::snprintf(text, sizeof(text), ICON_SATELLITE "  %s  %s to %s, up to %.0f\xc2\xb0 (%s to %s)",
						  pass.name.c_str(), FormatTime(p.rise).c_str(), FormatTime(p.set).c_str(), p.highestAt.altitude,
						  CompassPoint(p.riseAt.azimuth), CompassPoint(p.setAt.azimuth));
			if (ImGui::Selectable(text))
			{
				SetDate(p.highest);
				paused = true;
				GoToBody(pass.body);
				ShowToast(pass.name + " at its highest over " + observerName + ": paused (Space to run time)");
			}
			ImGui::SetItemTooltip("Highest at %s, in the %s. Click to go there, paused.", FormatTime(p.highest).c_str(),
								  CompassPoint(p.highestAt.azimuth));
			ImGui::PopID();
		}

		ImGui::Spacing();
		const std::string zone = FormatLocal(now, "%Z");
		UI::Hint(("Times are in this computer's time zone (" + zone +
				  "). Rises and sets are of the upper limb with the usual refraction; the planets' "
				  "are good to a minute or so.")
					 .c_str());
	}
} // namespace SV
