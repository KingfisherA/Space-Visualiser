// Starting in the state the debug hooks (DebugHooks.hpp) ask for
#include "SV/Application/Application.hpp"

#include <algorithm>
#include <cstdio>
#include <iostream>
#include <string>

#include "SV/Application/ApplicationInternal.hpp"
#include "SV/Application/DebugHooks.hpp"
#include "SV/Universe/CompactObject.hpp"
#include "SV/Universe/Galaxy.hpp"
#include "SV/Universe/Nebula.hpp"
#include "SV/Universe/PlanetarySystem.hpp"
#include "SV/Universe/Star.hpp"
#include "SV/Universe/StarSystem.hpp"

namespace SV
{
	void Application::ApplyStartupHooks()
	{
		const DebugHooks& hooks = GetDebugHooks();
		auto Turn = [&]
		{
			if (hooks.turnPitch)
				TurnCamera(camera, *hooks.turnPitch, *hooks.turnYaw);
		};

		if (hooks.date)
		{
			if (const std::optional<double> days = ParseDate(hooks.date->c_str()))
				SetDate(*days);
		}
		if (hooks.pause)
			paused = true;
		if (hooks.starView)
			starRenderer->surfaceView = (StarSurfaceView)std::clamp(*hooks.starView, 0, 3);
		if (hooks.skyGrid)
		{
			showConstellations = true;
			skyGrid = (SkyGrid)std::clamp(*hooks.skyGrid, 0, (int)SkyGrid::Count - 1);
		}

		// At a body (Earth unless SV_START names another)
		const std::string start = hooks.start.value_or("Earth");
		for (const NamedBody& namedBody : namedBodies)
		{
			if (namedBody.name != start)
				continue;
			followBody = namedBody.body;
			infoBody = (size_t)(&namedBody - namedBodies.data());
			cameraOrigin = followBody->GetPosition();
			camera.SetZoom((float)hooks.zoom.value_or(GO_TO_ZOOM) * followBody->GetScale().x);
			Turn();
		}
		solarSystem->SetRenderOrigin(cameraOrigin);
		camera.UpdateCamera(0.0f);
		UpdateProjectionMatrix();

		if (hooks.ui)
		{
			showSettings = hooks.HasUi("settings");
			showHelp = hooks.HasUi("help");
			showAbout = hooks.HasUi("about");
			showBrowse = hooks.HasUi("browse") || hooks.HasUi("events") || hooks.HasUi("tonight");
			if (hooks.HasUi("events"))
				browseTabRequest = BROWSE_TAB_EVENTS;
			if (hooks.HasUi("tonight"))
				browseTabRequest = BROWSE_TAB_TONIGHT;
			showDeveloper |= hooks.HasUi("developer");
			hudHidden = hooks.HasUi("hidden");
			if (const std::optional<std::string> search = hooks.GetUiSearch())
			{
				std::snprintf(landmarkFilter.data(), landmarkFilter.size(), "%s", search->c_str());
				searchOpen = true;
			}
		}

		// The test scenes, at SV_ZOOM and turned by SV_TURN
		if (hooks.galaxy)
		{
			SetSceneMode(SceneMode::Galaxy);
			SetGalaxyType((GalaxyType)std::clamp(*hooks.galaxy, 0, (int)GalaxyType::Count - 1));
			if (hooks.zoom)
				camera.SetZoom((float)*hooks.zoom);
			Turn();
			UpdateProjectionMatrix();
		}
		if (hooks.compact)
		{
			const CompactSystemType type =
				(CompactSystemType)std::clamp(*hooks.compact, 0, (int)CompactSystemType::Count - 1);
			SetSceneMode(IsBlackHoleSystem(type) ? SceneMode::BlackHole : SceneMode::Pulsar);
			SetCompactSystemType(type);
			if (hooks.zoom)
				camera.SetZoom((float)*hooks.zoom);
			Turn();
			UpdateProjectionMatrix();
		}
		if (hooks.nebula)
		{
			SetSceneMode(SceneMode::Nebula);
			SetNebulaType((NebulaType)std::clamp(*hooks.nebula, 0, (int)NebulaType::Count - 1));
			if (hooks.zoom)
				camera.SetZoom((float)*hooks.zoom);
			Turn();
			UpdateProjectionMatrix();
		}
		if (hooks.tour)
			StartTour((size_t)std::max(*hooks.tour, 0));
		if (hooks.stars)
		{
			SetSceneMode(SceneMode::Stars);
			SetStarSystemType((StarSystemType)std::clamp(*hooks.stars, 0, (int)StarSystemType::Count - 1));
			if (hooks.zoom)
				camera.SetZoom((float)*hooks.zoom);
			Turn();
			UpdateProjectionMatrix();
		}
	}

	void Application::ApplyLandmarkHook()
	{
		const DebugHooks& hooks = GetDebugHooks();
		if (!hooks.landmark || catalogue == nullptr)
			return;
		for (size_t i = 0; i < catalogue->landmarks.size(); i++)
		{
			const CatalogueLandmark& landmark = catalogue->landmarks[i];
			if (landmark.name.find(*hooks.landmark) == std::string::npos)
				continue;
			std::cout << "Going to " << landmark.name << std::endl;
			if (hooks.zoom) // pc
				MoveTo(lightSource->GetPosition() + landmark.position * PARSEC_IN_UNITS,
					   (float)(*hooks.zoom * PARSEC_IN_UNITS));
			else
				GoToLandmark(i);
			return;
		}
	}
} // namespace SV
