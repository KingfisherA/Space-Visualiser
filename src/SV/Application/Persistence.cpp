// What is kept between runs or saved to disk: the settings, the bookmarks and screenshots
#include "SV/Application/Application.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <iostream>
#include <limits>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/norm.hpp>
#include <glm/gtx/transform.hpp>
#include <imgui.h>
#include <imgui_internal.h>

#include "Dahlia/Events/KeyEvents.h"
#include "Dahlia/Events/MouseEvents.h"
#include "Dahlia/Graphics/BindGroup.h"
#include "Dahlia/Graphics/Buffer.h"
#include "Dahlia/Graphics/CommandList.h"
#include "Dahlia/Graphics/Framebuffer.h"
#include "Dahlia/Graphics/GraphicsPipeline.h"
#include "Dahlia/Graphics/Texture.h"
#include "Dahlia/Maths/Geometry.h"
#include "Dahlia/Maths/Maths.h"
#include "Dahlia/Platform/GPUContext.h"
#include "SV/Application/ApplicationInternal.hpp"
#include "SV/UI/Icons.hpp"
#include "SV/UI/Theme.hpp"
#include "SV/UI/Widgets.hpp"
#include "SV/Application/SplashScreen.hpp"
#include "SV/Graphics/AsyncTexture.hpp"
#include "SV/Graphics/DisplaySettings.hpp"
#include "SV/Graphics/ShaderSources.hpp"
#include "SV/Platform/Trackpad.hpp"
#include "SV/Universe/CompactObject.hpp"
#include "SV/Universe/Galaxy.hpp"
#include "SV/Universe/MoonData.hpp"
#include "SV/Universe/Moon.hpp"
#include "SV/Universe/Nebula.hpp"
#include "SV/Universe/PlanetarySystem.hpp"
#include "SV/Universe/SolarSystem.hpp"
#include "SV/Universe/StarSystem.hpp"

namespace SV
{
	std::vector<Application::Setting> Application::GetSettings()
	{
		std::vector<Setting> settings;
		auto Bool = [&settings](const char* key, bool* value)
		{
			settings.push_back({ key, [value]
								 { return std::string(*value ? "1" : "0"); },
								 [value](const std::string& text)
								 { *value = text == "1"; } });
		};
		auto Float = [&settings](const char* key, float* value, const float min,
								 const float max)
		{
			settings.push_back({ key, [value]
								 { return std::to_string(*value); },
								 [value, min, max](const std::string& text)
								 {
									 const float number = std::strtof(text.c_str(), nullptr);
									 if (std::isfinite(number))
										 *value = std::clamp(number, min, max);
								 } });
		};
		auto Int = [&settings](const char* key, int* value, const int min,
							   const int max)
		{
			settings.push_back({ key, [value]
								 { return std::to_string(*value); },
								 [value, min, max](const std::string& text)
								 {
									 *value = std::clamp(std::atoi(text.c_str()), min, max);
								 } });
		};
		auto Enum = [&settings](const char* key, auto* value, const int count)
		{
			settings.push_back(
				{ key, [value]
				  { return std::to_string((int)*value); },
				  [value, count](const std::string& text)
				  {
					  *value = (std::remove_reference_t<decltype(*value)>)std::clamp(
						  std::atoi(text.c_str()), 0, count - 1);
				  } });
		};

		auto Double = [&settings](const char* key, double* value, const double min,
								  const double max)
		{
			settings.push_back({ key, [value]
								 {
									 char text[32];
									 std::snprintf(text, sizeof(text), "%.6f", *value);
									 return std::string(text); },
								 [value, min, max](const std::string& text)
								 {
									 const double number = std::strtod(text.c_str(), nullptr);
									 if (std::isfinite(number))
										 *value = std::clamp(number, min, max);
								 } });
		};
		auto Text = [&settings](const char* key, std::string* value)
		{
			settings.push_back({ key, [value]
								 { return *value; },
								 [value](const std::string& text)
								 { *value = text; } });
		};

		DisplaySettings& display = GetDisplaySettings();
		Enum("toneMap", &display.toneMap, (int)ToneMapOperator::Count);
		Bool("autoExposure", &display.autoExposure);
		Enum("display.windowMode", &display.windowMode, (int)WindowMode::Count);
		Int("display.fullscreenHeight", &display.fullscreenHeight, 0, 8640);
		Int("display.windowedHeight", &display.windowedHeight, 0, 8640);
		Enum("display.volumetricQuality", &display.volumetricQuality,
			 (int)VolumetricQuality::Count);
		Bool("display.adaptiveQuality", &display.adaptiveQuality);
		Bool("display.vsync", &display.vsync);
		Int("display.frameRateCap", &display.frameRateCap, 0, 1000);
		Bool("display.batterySaver", &display.batterySaver);
		Bool("display.idleThrottle", &display.idleThrottle);
		Float("exposure", &exposure, 0.0f, 100.0f);
		Float("sceneBloom", &sceneBloom, 0.0f, 1.0f);
		Float("auroraBrightness", &auroraBrightness, 0.0f, 5.0f);
		Bool("showGrid", &showGrid);
		Bool("showLabels", &showLabels);
		Bool("showOrbits", &showOrbits);
		Bool("showSmallBodies", &showSmallBodies);
		Bool("showCometTails", &showCometTails);
		Bool("showSpacecraft", &showSpacecraft);
		Bool("showSatellites", &showSatellites);
		Bool("showConstellations", &showConstellations);
		Enum("skyGrid", &skyGrid, (int)SkyGrid::Count);
		Float("daysPerSecond", &daysPerSecond, MIN_DAYS_PER_SECOND,
			  MAX_DAYS_PER_SECOND);
		Bool("showUniverse", &showUniverse);
		Bool("ui.idleFade", &idleFade);
		Bool("ui.developer", &showDeveloper);
		Text("observer.name", &observerName);
		Double("observer.latitude", &observer.latitude, -90.0, 90.0);
		Double("observer.longitude", &observer.longitude, -180.0, 180.0);
		if (starRenderer != nullptr)
		{
			StarRenderer& stars = *starRenderer;
			Enum("stars.surfaceView", &stars.surfaceView, 4);
			Float("stars.sunspots", &stars.sunspots, 0.0f, 1.5f);
			Float("stars.hydrogenEmission", &stars.hydrogenEmission, 0.0f, 4.0f);
			Float("stars.solarFlares", &stars.solarFlares, 0.0f, 2.0f);
			Float("stars.flareIntensity", &stars.flareIntensity, 0.0f, 2.0f);
		}
		if (planetRenderer != nullptr)
		{
			Float("faintRingGain", &planetRenderer->diffuseRingGain, 0.0f, 3000.0f);
			Bool("planets.proceduralJupiter", &planetRenderer->proceduralJupiter);
			Float("planets.jupiterCloudSpeed", &planetRenderer->jupiterCloudSpeed, 0.0f, 10.0f);
		}
		if (cometRenderer != nullptr)
			Float("cometGlow", &cometRenderer->brightness, 0.05f, 20.0f);
		if (smallBodyRenderer != nullptr)
			Float("asteroidBrightness", &smallBodyRenderer->brightness, 0.05f, 20.0f);
		if (universeRenderer != nullptr)
		{
			UniverseRenderer& universe = *universeRenderer;
			Bool("universe.stars", &universe.showStars);
			Bool("universe.milkyWay", &universe.showMilkyWay);
			Bool("universe.cacheMilkyWay", &universe.cacheMilkyWay);
			Bool("universe.galaxies", &universe.showGalaxies);
			Bool("universe.nebulae", &universe.showNebulae);
			Bool("universe.neutronStars", &universe.showNeutronStars);
			Bool("universe.blackHoles", &universe.showBlackHoles);
			Bool("universe.clusters", &universe.showClusters);
			Bool("universe.exoplanets", &universe.showExoplanets);
			Bool("universe.zoomGain", &universe.zoomGain);
			Float("universe.exposure", &universe.exposure, 0.5f, 200.0f);
			Float("universe.starBrightness", &universe.starBrightness, 0.05f, 20.0f);
			Float("universe.milkyWayBrightness", &universe.milkyWayBrightness, 0.0f,
				  20.0f);
			Float("universe.solarSystemMilkyWay", &universe.solarSystemMilkyWay,
				  0.005f, 1.0f);
			Float("universe.galaxyBrightness", &universe.galaxyBrightness, 0.05f,
				  20.0f);
			Float("universe.nebulaBrightness", &universe.nebulaBrightness, 0.05f,
				  20.0f);
			Float("universe.clusterBrightness", &universe.clusterBrightness, 0.05f,
				  20.0f);
			Float("universe.markers", &universe.markerBrightness, 0.0f, 5.0f);
			Float("universe.bloom", &universe.bloom, 0.0f, 2.0f);
		}
		return settings;
	}

	void Application::ApplySettings()
	{
		const std::vector<Setting> settings = GetSettings();
		for (const auto& [key, value] : savedSettings)
		{
			for (const Setting& setting : settings)
			{
				if (setting.key == key)
					setting.set(value);
			}
		}
		// The names last gone to from the search, latest first
		if (recentSearches.empty())
		{
			for (const auto& [key, value] : savedSettings)
			{
				if (key == "recent" && !value.empty())
					recentSearches.push_back(value);
			}
		}
		// Bookmarks: name|body|x|y|z|zoom|pitch|yaw|days
		if (bookmarks.empty())
		{
			for (const auto& [key, value] : savedSettings)
			{
				if (key != "bookmark")
					continue;
				std::vector<std::string> fields;
				size_t start = 0;
				while (true)
				{
					const size_t bar = value.find('|', start);
					fields.push_back(value.substr(start, bar - start));
					if (bar == std::string::npos)
						break;
					start = bar + 1;
				}
				if (fields.size() != 9)
					continue;
				Bookmark bookmark;
				bookmark.name = fields[0];
				bookmark.body = fields[1];
				bookmark.origin = glm::dvec3(std::strtod(fields[2].c_str(), nullptr),
											 std::strtod(fields[3].c_str(), nullptr),
											 std::strtod(fields[4].c_str(), nullptr));
				bookmark.zoom = std::strtof(fields[5].c_str(), nullptr);
				bookmark.pitch = std::strtof(fields[6].c_str(), nullptr);
				bookmark.yaw = std::strtof(fields[7].c_str(), nullptr);
				bookmark.days = std::strtod(fields[8].c_str(), nullptr);
				if (std::isfinite(bookmark.zoom) && bookmark.zoom > 0.0f)
					bookmarks.push_back(bookmark);
			}
		}
	}

	void Application::SaveSettings()
	{
		SettingsEntries entries;
		const std::vector<Setting> settings = GetSettings();
		for (const Setting& setting : settings)
			entries.emplace_back(setting.key, setting.get());
		// Those whose renderers never loaded (such as without the catalogues) are
		// kept as they were
		for (const auto& [key, value] : savedSettings)
		{
			if (key == "bookmark" || key == "recent")
				continue;
			bool listed = false;
			for (const Setting& setting : settings)
				listed |= setting.key == key;
			if (!listed)
				entries.emplace_back(key, value);
		}
		for (const Bookmark& bookmark : bookmarks)
		{
			char text[512];
			std::snprintf(text, sizeof(text), "%s|%s|%.17g|%.17g|%.17g|%.9g|%.9g|%.9g|%.17g",
						  bookmark.name.c_str(), bookmark.body.c_str(),
						  bookmark.origin.x, bookmark.origin.y, bookmark.origin.z,
						  bookmark.zoom, bookmark.pitch, bookmark.yaw, bookmark.days);
			entries.emplace_back("bookmark", text);
		}
		for (const std::string& name : recentSearches)
			entries.emplace_back("recent", name);
		if (!WriteSettings(settingsPath, entries))
			std::cerr << "Couldn't save the settings to \"" << settingsPath.string()
					  << "\"\n";
	}

	void Application::RecordDefaultSettings()
	{
		for (const Setting& setting : GetSettings())
		{
			bool recorded = false;
			for (const auto& [key, value] : defaultSettings)
				recorded |= key == setting.key;
			if (!recorded)
				defaultSettings.emplace_back(setting.key, setting.get());
		}
	}

	void Application::ResetSettings(const std::initializer_list<const char*> keys)
	{
		const std::vector<Setting> settings = GetSettings();
		for (const char* key : keys)
		{
			for (const auto& [defaultKey, value] : defaultSettings)
			{
				if (defaultKey != key)
					continue;
				for (const Setting& setting : settings)
				{
					if (setting.key == key)
						setting.set(value);
				}
			}
		}
	}

	void Application::AddBookmark(std::string name)
	{
		std::replace(name.begin(), name.end(), '|', '/');
		if (name.empty())
			name = FormatDate(solarSystem->GetTime());
		bookmarks.push_back(MakeBookmark(name));
		ShowToast("Saved the view as \"" + name + "\"", UI::Toasts::Kind::Success);
	}

	Application::Bookmark Application::MakeBookmark(const std::string& name) const
	{
		Bookmark bookmark;
		bookmark.name = name;
		const sRef<CelestrialBody>& body = isTravelling ? travelBody : followBody;
		for (const NamedBody& namedBody : namedBodies)
		{
			if (body != nullptr && namedBody.body == body)
				bookmark.body = namedBody.name;
		}
		bookmark.origin = isTravelling && travelBody == nullptr
							  ? travelPoint
							  : cameraOrigin + glm::dvec3(camera.GetCentrePosition());
		bookmark.zoom = isTravelling ? travelZoom : camera.GetZoom();
		bookmark.pitch = camera.GetPitch();
		bookmark.yaw = camera.GetYaw();
		bookmark.days = solarSystem->GetTime();
		return bookmark;
	}

	void Application::GoToBookmark(const Bookmark& bookmark)
	{
		if (sceneMode != SceneMode::SolarSystem)
			SetSceneMode(SceneMode::SolarSystem);
		SetDate(bookmark.days);
		sRef<CelestrialBody> body;
		for (const NamedBody& namedBody : namedBodies)
		{
			if (!bookmark.body.empty() && namedBody.name == bookmark.body)
				body = namedBody.body;
		}
		if (body != nullptr)
			MoveTo(body, bookmark.zoom);
		else
			MoveTo(bookmark.origin, bookmark.zoom);
		TurnCamera(camera, bookmark.pitch - camera.GetPitch(),
				   bookmark.yaw - camera.GetYaw());
	}

	void Application::SaveScreenshot()
	{
		// In the user's Pictures folder
#ifdef _WIN32
		const char* home = std::getenv("USERPROFILE");
#else
		const char* home = std::getenv("HOME");
#endif
		const std::filesystem::path directory =
			std::filesystem::path(home != nullptr ? home : ".") / "Pictures" /
			"Space Visualiser";
		std::error_code error;
		std::filesystem::create_directories(directory, error);

		const std::time_t now = std::time(nullptr);
		std::tm local{};
#ifdef _WIN32
		localtime_s(&local, &now);
#else
		localtime_r(&now, &local);
#endif
		char name[96];
		std::strftime(name, sizeof(name), "Space Visualiser %Y-%m-%d at %H.%M.%S.png",
					  &local);
		const std::filesystem::path path = directory / name;

		// The viewport's colour, as RGB (its alpha isn't meaningful)
		const sRef<DH::Texture2D> texture =
			mViewportFramebuffer->GetAttachmentTexture(0);
		const DH::Format format = texture->GetFormat();
		if (format != DH::Format::RGBA8 && format != DH::Format::BGRA8)
		{
			ShowToast("Screenshots need an 8 bit viewport", UI::Toasts::Kind::Warning);
		}
		else
		{
			std::vector<uint8_t> pixels(texture->GetReadSize());
			texture->ReadData(pixels.data());
			const size_t count = pixels.size() / 4;
			std::vector<uint8_t> rgb(count * 3);
			const bool bgra = format == DH::Format::BGRA8;
			for (size_t i = 0; i < count; i++)
			{
				rgb[3 * i] = pixels[4 * i + (bgra ? 2 : 0)];
				rgb[3 * i + 1] = pixels[4 * i + 1];
				rgb[3 * i + 2] = pixels[4 * i + (bgra ? 0 : 2)];
			}
			const bool saved =
				DH::WritePNG(path.string(), (uint32_t)texture->GetWidth(),
							 (uint32_t)texture->GetHeight(), 3, rgb.data());
			const std::string message = saved ? "Saved " + path.filename().string() +
													" in Pictures/Space Visualiser"
											  : "Couldn't save " + path.string();
			std::cout << message << std::endl;
			ShowToast(message, saved ? UI::Toasts::Kind::Success
									 : UI::Toasts::Kind::Warning);
		}
	}
} // namespace SV
