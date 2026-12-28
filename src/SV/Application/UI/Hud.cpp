// The heads-up display over the viewport: the status of the camera, the help, and the actions
// behind its buttons and keys. Its bars are in TopBar.cpp (the menu, search and where the camera
// is), TimeBar.cpp and LayerBar.cpp.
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
#include "SV/Graphics/Profiler.hpp"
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

	// ---- Actions ----------------------------------------------------------------

	void Application::CreateActions()
	{
		const auto inSolarSystem = [this]
		{
			return sceneMode == SceneMode::SolarSystem;
		};
		auto Toggle = [&](const char* id, const char* label, const char* icon,
						  const DH::KeyCode key, bool* value, const char* tooltip,
						  std::function<bool()> available = {})
		{
			Action action;
			action.id = id;
			action.label = label;
			action.icon = icon;
			action.key = key;
			action.tooltip = tooltip;
			action.run = [value]
			{ *value = !*value; };
			action.isOn = [value]
			{ return *value; };
			action.available = std::move(available);
			actions.push_back(std::move(action));
		};
		auto Command = [&](const char* id, const char* label, const char* icon,
						   const DH::KeyCode key, const bool command,
						   const char* keyName, std::function<void()> run,
						   std::function<bool()> available = {})
		{
			Action action;
			action.id = id;
			action.label = label;
			action.icon = icon;
			action.key = key;
			action.command = command;
			action.keyName = keyName;
			action.run = std::move(run);
			action.available = std::move(available);
			actions.push_back(std::move(action));
		};

		// What is drawn
		Toggle("labels", "Labels", ICON_LABELS, DH::KeyCode::K_L, &showLabels,
			   "The names of the bodies, stars, nebulae and galaxies. Click a name "
			   "to select it.");
		Toggle("orbits", "Orbits", ICON_ORBIT, DH::KeyCode::K_O, &showOrbits,
			   "The planets' and dwarf planets' orbits, and the regular moons' of the "
			   "planet you are at. Each is brightest at its body, fading around the "
			   "orbit behind it.",
			   inSolarSystem);
		Toggle("grid", "Ecliptic grid", ICON_GRID, DH::KeyCode::K_G, &showGrid,
			   "A grid in the plane of the Earth's orbit, at the scale of the view",
			   inSolarSystem);
		Toggle("constellations", "Constellations", ICON_CONSTELLATIONS,
			   DH::KeyCode::K_C, &showConstellations,
			   "The constellations' stick figures and names. They fade out as you "
			   "leave the Sun's neighbourhood, where the sky's directions stop "
			   "matching its stars.",
			   inSolarSystem);
		Toggle("asteroids", "Asteroids and Kuiper belt", ICON_ASTEROIDS,
			   DH::KeyCode::K_B, &showSmallBodies,
			   "Asteroids and trans-Neptunian objects brighter than absolute "
			   "magnitude 15 (JPL Small-Body Database), on their orbits. Tinted by "
			   "population: the main belt sand, near-Earth objects orange, Jupiter's "
			   "Trojans violet, centaurs green and the Kuiper belt blue.",
			   [this, inSolarSystem]
			   {
				   return inSolarSystem() && smallBodyRenderer != nullptr;
			   });
		Toggle("cometTails", "Comet tails", ICON_COMET, DH::KeyCode::K_T,
			   &showCometTails,
			   "Comets' comae, their blue ion tails (straight away from the Sun) and "
			   "their yellowish dust tails (curving back along their orbits). They "
			   "grow as a comet nears the Sun, from about 5 AU in: select a comet and "
			   "go to its next perihelion, or try Halley in February 1986, Hale-Bopp "
			   "in April 1997 or NEOWISE in July 2020.",
			   inSolarSystem);
		Toggle("spacecraft", "Spacecraft", ICON_ROCKET, DH::KeyCode::K_P,
			   &showSpacecraft,
			   "Spacecraft on their real paths (from JPL Horizons), with where they "
			   "have been: the Voyagers, the Pioneers, New Horizons, Cassini, Juno, "
			   "Parker Solar Probe and the James Webb Space Telescope. Go back to "
			   "1977 to follow the Voyagers' grand tour.",
			   inSolarSystem);
		Toggle("satellites", "Satellites", ICON_SATELLITE, DH::KeyCode::K_I,
			   &showSatellites,
			   "Earth's satellites on their orbits, from their latest elements "
			   "(CelesTrak): the space stations and the brightest satellites. Shown "
			   "within a month of when their elements were measured: refresh them with "
			   "Tools/Catalogues/download_catalogues.py --satellites.",
			   inSolarSystem);
		Toggle("universe", "The universe", ICON_TELESCOPE, DH::KeyCode::K_U,
			   &showUniverse,
			   "The stars, the Milky Way, other galaxies, nebulae, pulsars and black "
			   "holes of the catalogues, seen as you zoom out of the solar system",
			   inSolarSystem);

		// Time
		Command(
			"pause", "Pause", ICON_PAUSE, DH::KeyCode::K_SPACE, false, "Space",
			[this]
			{ paused = !paused; }, inSolarSystem);
		actions.back().isOn = [this]
		{ return paused; };
		Command(
			"reverse", "Run time backwards", ICON_REWIND, DH::KeyCode::K_R, false,
			nullptr, [this]
			{ timeDirection = -timeDirection; }, inSolarSystem);
		actions.back().isOn = [this]
		{ return timeDirection < 0; };
		Command(
			"slower", "Slow time down", nullptr, DH::KeyCode::K_COMMA, false, ",",
			[this]
			{
				daysPerSecond = std::max(daysPerSecond * 0.5f, MIN_DAYS_PER_SECOND);
			},
			inSolarSystem);
		Command(
			"faster", "Speed time up", nullptr, DH::KeyCode::K_PERIOD, false, ".",
			[this]
			{
				daysPerSecond = std::min(daysPerSecond * 2.0f, MAX_DAYS_PER_SECOND);
			},
			inSolarSystem);
		Command(
			"now", "Go to now", ICON_CLOCK, DH::KeyCode::K_N, false, nullptr,
			[this]
			{
				SetDate(Universe::DaysSinceJ2000Now());
				dateInput[0] = '\0';
			},
			inSolarSystem);

		// The view
		Command("exposureDown", "Darker", nullptr, DH::KeyCode::K_MINUS, false, "-",
				[this]
				{ exposure = std::max(exposure - 0.5f, 0.0f); });
		Command("exposureUp", "Brighter", nullptr, DH::KeyCode::K_EQUAL, false, "=",
				[this]
				{ exposure += 0.5f; });
		Command("screenshot", "Screenshot", ICON_CAMERA, DH::KeyCode::K_F12, false,
				"F12", [this]
				{ screenshotRequested = true; });
		actions.back().tooltip =
			"Saves the view (without the interface) as a PNG in Pictures/Space "
			"Visualiser";
		Command("fullscreen", "Fullscreen", nullptr, DH::KeyCode::K_F11, false,
				"F11", []
				{
            DisplaySettings &display = GetDisplaySettings();
            display.windowMode = display.windowMode == WindowMode::Fullscreen
                                     ? WindowMode::Windowed
                                     : WindowMode::Fullscreen; });
		actions.back().isOn = []
		{
			return GetDisplaySettings().windowMode == WindowMode::Fullscreen;
		};
#ifdef __APPLE__
		actions.back().tooltip = "Covers the screen, as the window's green button "
								 "(also Cmd+Ctrl+F)";
#endif
		Command("hideInterface", "Hide the interface", ICON_EYE_OFF,
				DH::KeyCode::K_H, false, nullptr, [this]
				{
            hudHidden = !hudHidden;
            hudHiddenTime = ImGui::GetTime(); });
		actions.back().isOn = [this]
		{ return hudHidden; };

		// Windows
		Command("search", "Find", ICON_SEARCH, DH::KeyCode::K_K, true, nullptr,
				[this]
				{
					hudHidden = false;
					focusSearch = true;
				});
		Command("browse", "Browse", ICON_BROWSE, DH::KeyCode::K_E, true, nullptr,
				[this]
				{ showBrowse = !showBrowse; });
		actions.back().isOn = [this]
		{ return showBrowse; };
		actions.back().tooltip =
			"The solar system's bodies, places in the universe, and your bookmarks";
		Command("settings", "Settings", ICON_SETTINGS, DH::KeyCode::K_COMMA, true,
				",", [this]
				{ showSettings = !showSettings; });
		actions.back().isOn = [this]
		{ return showSettings; };
		Command("help", "Controls", ICON_HELP, DH::KeyCode::K_F1, false, "F1",
				[this]
				{ showHelp = !showHelp; });
		actions.back().isOn = [this]
		{ return showHelp; };
		Command("about", "About and credits", ICON_INFO, DH::KeyCode::UNKNOWN, false,
				nullptr, [this]
				{ showAbout = !showAbout; });
		actions.back().isOn = [this]
		{ return showAbout; };
		Command("developer", "Developer tools", ICON_DEVELOPER,
				DH::KeyCode::K_GRAVE_ACCENT, false, "`",
				[this]
				{ showDeveloper = !showDeveloper; });
		actions.back().isOn = [this]
		{ return showDeveloper; };
		actions.back().tooltip =
			"The test scenes (a galaxy, black hole, pulsar, nebula or star system "
			"alone), their parameters, the camera and the renderer";

		// Developer: how the solar system's meshes are drawn
		Command("solid", "Solid", nullptr, DH::KeyCode::K_1, false, nullptr,
				[this]
				{ polygonMode = DH::PolygonMode::Solid; });
		Command("wireframe", "Wireframe", nullptr, DH::KeyCode::K_2, false, nullptr,
				[this]
				{ polygonMode = DH::PolygonMode::Lines; });
		Command("points", "Points", nullptr, DH::KeyCode::K_3, false, nullptr,
				[this]
				{ polygonMode = DH::PolygonMode::Points; });
	}

	const Application::Action* Application::FindAction(const char* id) const
	{
		for (const Action& action : actions)
		{
			if (std::string_view(action.id) == id)
				return &action;
		}
		return nullptr;
	}

	std::string Application::GetShortcutText(const Action& action)
	{
		if (action.key == DH::KeyCode::UNKNOWN)
			return {};
		std::string key;
		if (action.keyName != nullptr)
			key = action.keyName;
		else if ((int)action.key >= 32 && (int)action.key < 127)
			key = std::string(1, (char)action.key);
		return action.command ? std::string(COMMAND_NAME) + "+" + key : key;
	}

	void Application::ActionButton(const char* id)
	{
		const Action* action = FindAction(id);
		if (action == nullptr || (action->available && !action->available()))
			return;
		const bool on = action->isOn && action->isOn();
		const std::string shortcut = GetShortcutText(*action);
		std::string tooltip = action->label;
		if (!shortcut.empty())
			tooltip += "  (" + shortcut + ")";
		if (action->tooltip != nullptr)
			tooltip += std::string("\n") + action->tooltip;
		ImGui::PushID(id);
		if (UI::IconButton(action->icon, tooltip.c_str(), on))
			action->run();
		ImGui::PopID();
	}

	void Application::ActionMenuItem(const char* id)
	{
		const Action* action = FindAction(id);
		if (action == nullptr)
			return;
		const bool available = !action->available || action->available();
		const std::string shortcut = GetShortcutText(*action);
		std::string label = action->icon != nullptr
								? std::string(action->icon) + "  " + action->label
								: std::string("      ") + action->label;
		label += std::string("##") + id;
		if (ImGui::MenuItem(label.c_str(), shortcut.empty() ? nullptr : shortcut.c_str(),
							action->isOn && action->isOn(), available))
			action->run();
		if (action->tooltip != nullptr)
			ImGui::SetItemTooltip("%s", action->tooltip);
	}

	bool Application::OnKeyPressed(DH::KeyPressedEvent& e)
	{
		GraphicsApp::OnKeyPressed(e);
		lastActivityTime = ImGui::GetTime();
		// Not while typing (WantCaptureKeyboard would also block them whenever any
		// window, the viewport included, is focused, as ImGui's keyboard navigation
		// is enabled)
		if (ImGui::GetIO().WantTextInput)
			return false;

		const DH::KeyCode key = e.GetKeyCode();
		const int mods = e.GetModifiers();
		const bool command = (mods & COMMAND_MOD) != 0;

		// Esc closes the window on top, then the info card
		if (key == DH::KeyCode::K_ESCAPE)
		{
			if (ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId))
				return false;
			if (showAbout)
				showAbout = false;
			else if (showHelp)
				showHelp = false;
			else if (searchOpen)
				searchOpen = false;
			else if (showSettings)
				showSettings = false;
			else if (showBrowse)
				showBrowse = false;
			else if (hudHidden)
				hudHidden = false;
			else
			{
				infoBody.reset();
				infoLandmark.reset();
			}
			return false;
		}
		// ? (Shift + /) shows the help too
		if (key == DH::KeyCode::K_SLASH && (mods & DH::MOD_BIT_SHIFT) != 0)
		{
			showHelp = !showHelp;
			return false;
		}
		// Cmd/Ctrl + F finds, as Cmd/Ctrl + K
		if (key == DH::KeyCode::K_F && command)
		{
			hudHidden = false;
			focusSearch = true;
			return false;
		}

		for (const Action& action : actions)
		{
			// (Some have no key, and keys GLFW doesn't know are UNKNOWN too)
			if (action.key == DH::KeyCode::UNKNOWN || action.key != key || action.command != command)
				continue;
			if (action.available && !action.available())
				continue;
			action.run();
			break;
		}
		return false;
	}

	// ---- The viewport -------------------------------------------------------------

	void Application::RenderViewportWindow()
	{
		// The whole window, behind everything else
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		ImGui::SetNextWindowPos(viewport->WorkPos);
		ImGui::SetNextWindowSize(viewport->WorkSize);
		ImGui::SetNextWindowViewport(viewport->ID);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
		ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 1.0f));
		constexpr ImGuiWindowFlags flags =
			ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
			ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking |
			ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus |
			ImGuiWindowFlags_NoScrollWithMouse;
		const bool open = ImGui::Begin(mViewportName.c_str(), nullptr, flags);
		ImGui::PopStyleColor();
		ImGui::PopStyleVar(3);
		if (!open)
		{
			isViewportHovered = false;
			ImGui::End();
			return;
		}

		mIsViewportFocused = ImGui::IsWindowFocused();
		// The framebuffer: the window's size in points, at the display's pixels per
		// point if rendering at full resolution (it is resized to this before the
		// next frame, when OnViewportResize takes up the new scale)
		const ImVec2 available = ImGui::GetContentRegionAvail();
		// The display's resolution, or fullscreen, the one chosen (the image is
		// scaled up to fill the screen)
		DisplaySettings& display = GetDisplaySettings();
		const float displayScale =
			std::max(ImGui::GetIO().DisplayFramebufferScale.y, 1.0f);
		display.displayScale = displayScale;
		pendingPixelScale = displayScale;
		if (mWindow->GetDisplayMode() == DH::DisplayMode::Fullscreen &&
			display.fullscreenHeight > 0 && available.y > 0.0f)
			pendingPixelScale =
				std::min((float)display.fullscreenHeight / available.y, displayScale);
		// (A little over, so the chosen height isn't floored to a pixel less)
		mViewPortPanelSize =
			ImVec2(std::floor(available.x * pendingPixelScale + 0.01f),
				   std::floor(available.y * pendingPixelScale + 0.01f));
		// (Not over the popups opened from it, such as a body's menu)
		isViewportHovered = ImGui::IsWindowHovered(
			ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_NoPopupHierarchy);

		// Render target textures are stored bottom-up on OpenGL, so flip V there
		const bool flipV = DH::GPUContext::Get()->GetLimits().textureOriginBottomLeft;
		ImGui::Image(
			(ImTextureID)mViewportFramebuffer->GetAttachmentTexture(0)->GetImGuiID(),
			ImVec2(GetViewportSize().x, GetViewportSize().y),
			ImVec2(0.0f, flipV ? 1.0f : 0.0f), ImVec2(1.0f, flipV ? 0.0f : 1.0f));
		// (The labels are placed from the image's top left)
		ImGui::SetCursorPos(ImVec2(0.0f, 0.0f));

		labelRects.clear();
		if (sceneMode != SceneMode::SolarSystem)
		{
			selectedBody.reset();
			if (sceneMode == SceneMode::Galaxy && showLabels)
				DrawGalaxyLabels();
			if (sceneMode == SceneMode::Nebula && showLabels)
				DrawNebulaLabels();
			if (sceneMode == SceneMode::Stars && showLabels)
				DrawStarLabels();
			if ((sceneMode == SceneMode::BlackHole || sceneMode == SceneMode::Pulsar) &&
				showLabels)
				DrawCompactObjectLabels();
		}
		else
		{
			if (showLabels && IsSolarSystemShown())
				DrawLabels();
			landmarkLabelRects.clear();
			if (showLabels)
				DrawConstellationLabels();
			if (showLabels && showUniverse && universeRenderer != nullptr)
			{
				DrawUniverseLabels();
				DrawExoplanetLabels();
			}
			if (!hudHidden)
				DrawCrosshair();
			// (A click on a landmark's label doesn't select a body behind it)
			if (!UpdateLandmarkSelection() && IsSolarSystemShown())
				UpdateBodySelection();
		}
		ImGui::End();
	}

	void Application::UpdateWindowMode()
	{
		// Once the settings have been read (in CreateScene)
		if (loadStage < LoadStage::Precompute)
			return;
		DisplaySettings& display = GetDisplaySettings();
		const DH::DisplayMode actual = mWindow->GetDisplayMode();
		if (!windowModeStarted)
		{
			windowModeStarted = true;
			windowResizeRequested = display.windowedHeight > 0;
			requestedDisplayMode = actual;
		}

		// The setting changed: ask the window
		const DH::DisplayMode mode = display.windowMode == WindowMode::Fullscreen
										 ? DH::DisplayMode::Fullscreen
										 : DH::DisplayMode::Windowed;
		if (mode != requestedDisplayMode)
		{
			mWindow->SetDisplayMode(mode);
			requestedDisplayMode = mode;
			displayModeRequestTime = ImGui::GetTime();
			lastWindowSize = { 0, 0 };
			return;
		}
		// The window changed by itself (macOS's green button or Cmd+Ctrl+F), or
		// didn't change as asked (in the middle of another change): the setting
		// follows it
		if (actual != requestedDisplayMode)
		{
			if (ImGui::GetTime() - displayModeRequestTime < DISPLAY_MODE_SECONDS)
				return;
			requestedDisplayMode = actual;
			display.windowMode = actual == DH::DisplayMode::Fullscreen
									 ? WindowMode::Fullscreen
									 : WindowMode::Windowed;
			lastWindowSize = { 0, 0 };
			return;
		}
		if (mode != DH::DisplayMode::Windowed)
			return;

		const DH::Dimension2D size = mWindow->GetFramebufferSize();
		if (windowResizeRequested)
		{
			windowResizeRequested = false;
			for (const Resolution& resolution : GetResolutions(true))
			{
				if ((int)resolution.height != display.windowedHeight)
					continue;
				requestedWindowSize = { resolution.width, resolution.height };
				mWindow->SetFramebufferSize(requestedWindowSize);
				lastWindowSize = size;
				return;
			}
			// (It no longer fits, as on a smaller display)
			display.windowedHeight = 0;
		}

		// Resized by hand (or by the system), to none of the resolutions
		auto Near = [](const DH::Dimension2D a, const DH::Dimension2D b)
		{
			return std::abs((long)a.x - (long)b.x) <= 2 &&
				   std::abs((long)a.y - (long)b.y) <= 2;
		};
		if (display.windowedHeight > 0 && lastWindowSize != DH::Dimension2D{ 0, 0 } &&
			size != lastWindowSize && !Near(size, requestedWindowSize))
			display.windowedHeight = 0;
		lastWindowSize = size;
	}

	std::vector<Resolution> Application::GetResolutions(const bool windowed) const
	{
		// Fullscreen, the window's own size (on macOS, the screen less its notch)
		const DH::Dimension2D native =
			!windowed && mWindow->GetDisplayMode() == DH::DisplayMode::Fullscreen
				? mWindow->GetFramebufferSize()
				: mWindow->GetMonitorPixelSize();
		const DH::Dimension2D largest =
			windowed ? mWindow->GetMaxWindowedFramebufferSize() : native;
		return ResolutionsFor((uint32_t)native.x, (uint32_t)native.y,
							  mWindow->GetContentScaling().y, (uint32_t)largest.x,
							  (uint32_t)largest.y);
	}

	void Application::OnImGuiRender()
	{
		const CpuScope scope("Interface");
		UpdateWindowMode();

		// The scene's interface, once the scene has been rendered
		if (loadStage >= LoadStage::LoadTextures)
		{
			RenderViewportWindow();
			RenderHud();
		}

		if (splashScreen != nullptr)
			DrawSplashScreen();
	}

	float Application::GetHudMargin() const { return HUD_MARGIN * UI::GetScale(); }

	void Application::ShowToast(std::string text, const UI::Toasts::Kind kind)
	{
		toasts.Push(std::move(text), kind);
	}

	void Application::RenderHud()
	{
		const ImGuiIO& io = ImGui::GetIO();
		const double now = ImGui::GetTime();
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		const float margin = GetHudMargin();

		// Messages for the first run, and once the catalogues load
		if (loadStage == LoadStage::Loaded && !welcomeShown)
		{
			welcomeShown = true;
			if (firstRun)
				ShowToast("Welcome! Press F1 for the controls, or " +
						  std::string(COMMAND_NAME) + "+K to find anything.");
		}
		if (universeRenderer != nullptr && !catalogueToastShown)
		{
			catalogueToastShown = true;
			ShowToast("The universe has loaded: zoom out past the planets, or find a "
					  "star, nebula or galaxy",
					  UI::Toasts::Kind::Success);
		}

		// Fading while the mouse is still (if chosen), but not while it is over the
		// display, a menu is open or text is being typed
		if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f ||
			ImGui::IsAnyMouseDown() || io.MouseWheel != 0.0f)
			lastActivityTime = now;
		const bool busy = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId) ||
						  io.WantTextInput || searchOpen ||
						  (ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow) &&
						   !isViewportHovered);
		const bool idle = idleFade && !busy && now - lastActivityTime > IDLE_SECONDS;
		hudAlpha = UI::Approach(hudAlpha, idle ? IDLE_ALPHA : 1.0f, idle ? 2.0f : 14.0f);

		UpdateTour();

		if (hudHidden)
		{
			if (now - hudHiddenTime < HIDDEN_HINT_SECONDS)
			{
				const float alpha = (float)std::min(
					1.0, (HIDDEN_HINT_SECONDS - (now - hudHiddenTime)) / 0.4);
				if (UI::BeginHud("##HiddenHint", ImVec2(viewport->WorkSize.x * 0.5f, margin),
								 ImVec2(0.5f, 0.0f), alpha, ImGuiWindowFlags_NoInputs))
					ImGui::Text(ICON_EYE_OFF "  Interface hidden: press H to show it");
				UI::EndHud();
			}
			toasts.Draw(ImVec2(viewport->WorkSize.x - margin,
							   viewport->WorkSize.y - margin));
			return;
		}

		RenderTopBar();
		if (sceneMode == SceneMode::SolarSystem)
		{
			RenderTimeBar();
			RenderLayerBar();
		}
		else
		{
			timeBarHeight = 0.0f;
			timeBarWidth = 0.0f;
		}
		// The tour's caption takes the status' place
		if (tour)
			RenderTourCaption();
		else
			RenderStatus();
		RenderInfoCard();
		RenderBrowseWindow();
		RenderSettingsDrawer();
		RenderDeveloperWindow();
		RenderHelpWindow();
		RenderAboutWindow();
		if (showImGuiMetrics)
			ImGui::ShowMetricsWindow(&showImGuiMetrics);

		toasts.Draw(ImVec2(viewport->WorkSize.x - margin -
							   settingsSlide * (SETTINGS_DRAWER_WIDTH *
													ImGui::GetFontSize() +
												margin),
						   viewport->WorkSize.y - margin));
	}

	// ---- Status -----------------------------------------------------------------------

	void Application::RenderStatus()
	{
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		const float margin = GetHudMargin();

		// What the camera is doing, in the solar system scene
		std::string text;
		const char* icon = nullptr;
		std::function<void()> stop;
		const char* stopTooltip = nullptr;
		if (sceneMode != SceneMode::SolarSystem)
		{
			icon = ICON_TEST;
			text = GetSceneName(sceneMode);
			stop = [this]
			{ SetSceneMode(SceneMode::SolarSystem); };
			stopTooltip = "Back to the solar system";
		}
		else if (isTravelling)
		{
			icon = ICON_GO_TO;
			text = "Travelling";
			if (travelBody != nullptr)
			{
				for (const NamedBody& namedBody : namedBodies)
				{
					if (namedBody.body == travelBody)
						text = "Travelling to " + namedBody.name;
				}
			}
			else if (lastLandmark && catalogue != nullptr &&
					 *lastLandmark < catalogue->landmarks.size())
			{
				text = "Travelling to " + catalogue->landmarks[*lastLandmark].name;
			}
			stop = [this]
			{ StopFollowing(); };
			stopTooltip = "Stop here";
		}
		else if (followBody != nullptr)
		{
			for (const NamedBody& namedBody : namedBodies)
			{
				if (namedBody.body == followBody)
					text = "Following " + namedBody.name;
			}
			icon = ICON_FOLLOW;
			stop = [this]
			{ StopFollowing(); };
			stopTooltip = "Stop following it (panning or moving with W/A/S/D does too)";
		}
		if (text.empty())
			return;

		const float y = viewport->WorkSize.y - margin -
						(timeBarHeight > 0.0f ? timeBarHeight + margin : 0.0f);
		// (A pill: rounded by half its height)
		const float padding = 4.0f * UI::GetScale();
		ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,
							0.5f * ImGui::GetFrameHeight() + padding);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,
							ImVec2(10.0f * UI::GetScale(), padding));
		const bool open = UI::BeginHud("##Status", ImVec2(viewport->WorkSize.x * 0.5f, y),
									   ImVec2(0.5f, 1.0f), hudAlpha);
		ImGui::PopStyleVar(2);
		if (open)
		{
			ImGui::AlignTextToFramePadding();
			ImGui::TextColored(UI::Colours::ACCENT, "%s", icon);
			ImGui::SameLine();
			ImGui::TextUnformatted(text.c_str());
			if (stop)
			{
				ImGui::SameLine();
				ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
				if (sceneMode != SceneMode::SolarSystem)
				{
					if (UI::IconButton(ICON_SLIDERS, "Its parameters (developer tools)",
									   showDeveloper))
						showDeveloper = !showDeveloper;
					ImGui::SameLine(0.0f, 2.0f * UI::GetScale());
					if (UI::IconButton(ICON_EXIT, stopTooltip))
						stop();
				}
				else if (UI::IconButton(ICON_CLOSE, stopTooltip))
				{
					stop();
				}
				ImGui::PopStyleColor();
			}
		}
		UI::EndHud();
	}

	// ---- Help -------------------------------------------------------------------------

	void Application::RenderHelpWindow()
	{
		if (!showHelp)
			return;
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
									   viewport->WorkPos.y + viewport->WorkSize.y * 0.5f),
								ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
		ImGui::SetNextWindowSizeConstraints(
			ImVec2(0.0f, 0.0f), ImVec2(FLT_MAX, viewport->WorkSize.y - 4.0f * GetHudMargin()));
		ImGui::PushStyleColor(ImGuiCol_WindowBg, UI::Colours::PANEL_SOLID);
		const bool open = ImGui::Begin(
			ICON_HELP "  Controls###Help", &showHelp,
			ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse |
				ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking);
		ImGui::PopStyleColor();
		if (!open)
		{
			ImGui::End();
			return;
		}

		// A row: what it does, and how
		auto Row = [](const char* what, std::initializer_list<const char*> keys)
		{
			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex(0);
			ImGui::TextUnformatted(what);
			ImGui::TableSetColumnIndex(1);
			bool first = true;
			for (const char* key : keys)
			{
				if (!first)
					ImGui::SameLine(0.0f, 4.0f * UI::GetScale());
				first = false;
				if (key[0] == '+' || key[0] == '/')
					ImGui::TextDisabled("%s", key);
				else
					UI::KeyCap(key);
			}
		};
		auto Section = [](const char* icon, const char* title)
		{
			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex(0);
			ImGui::Dummy(ImVec2(0.0f, 4.0f * UI::GetScale()));
			UI::PushSemiBold();
			ImGui::TextColored(UI::Colours::ACCENT, "%s", icon);
			ImGui::SameLine();
			ImGui::TextUnformatted(title);
			UI::PopFont();
		};
		auto BeginRows = [](const char* id)
		{
			if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingFixedFit))
				return false;
			ImGui::TableSetupColumn("What", ImGuiTableColumnFlags_WidthFixed,
									ImGui::GetFontSize() * 12.0f);
			return true;
		};
		// An action's row, with its key
		auto ActionRow = [&Row](const Action& action, const char* label)
		{
			const std::string key = action.keyName != nullptr
										? action.keyName
										: std::string(1, (char)action.key);
			if (action.command)
				Row(label, { COMMAND_NAME, "+", key.c_str() });
			else
				Row(label, { key.c_str() });
		};

		// The mouse and trackpad on the left, the keys on the right
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,
							ImVec2(8.0f * UI::GetScale(), 4.0f * UI::GetScale()));
		if (ImGui::BeginTable("Columns", 2, ImGuiTableFlags_SizingFixedFit))
		{
			ImGui::TableSetupColumn("Pointer", ImGuiTableColumnFlags_WidthFixed,
									ImGui::GetFontSize() * 25.0f);
			ImGui::TableSetupColumn("Keys", ImGuiTableColumnFlags_WidthFixed,
									ImGui::GetFontSize() * 18.0f);
			ImGui::TableNextColumn();
			if (BeginRows("Pointer"))
			{
				Section(ICON_MOUSE, "Mouse");
				Row("Orbit", { "Drag" });
				Row("Pan", { "Right drag", "/", "Option", "+", "Drag" });
				Row("Zoom", { "Wheel", "/", "Shift", "+", "Drag" });
				Row("Select", { "Click" });
				Section(ICON_HAND, "Trackpad");
				Row("Orbit", { "Two finger scroll" });
				Row("Pan", { "Shift", "+", "Scroll" });
				Row("Zoom", { "Pinch", "/", COMMAND_NAME, "+", "Scroll" });
				Section(ICON_KEYBOARD, "Moving");
				Row("Move", { "W", "A", "S", "D" });
				Row("Find anything", { COMMAND_NAME, "+", "K" });
				Row("Close the top window", { "Esc" });
				Row("These controls", { "F1", "/", "?" });
				Section(ICON_DEVELOPER, "Developer");
				for (const Action& action : actions)
				{
					const std::string_view id = action.id;
					if (id == "developer")
						ActionRow(action, "Developer tools");
					else if (id == "solid")
						ActionRow(action, "Draw bodies solid");
					else if (id == "wireframe")
						ActionRow(action, "... as wireframes");
					else if (id == "points")
						ActionRow(action, "... as points");
				}
				ImGui::EndTable();
			}
			ImGui::TableNextColumn();
			if (BeginRows("Keys"))
			{
				Section(ICON_KEYBOARD, "Keys");
				for (const Action& action : actions)
				{
					const std::string_view id = action.id;
					if (action.key == DH::KeyCode::UNKNOWN || id == "search" ||
						id == "help" || id == "developer" || id == "solid" ||
						id == "wireframe" || id == "points")
						continue;
					ActionRow(action, action.label);
				}
				ImGui::EndTable();
			}
			ImGui::EndTable();
		}
		ImGui::PopStyleVar();
		ImGui::Spacing();
		UI::Hint("Panning or moving stops following a body. Go to a body (from its "
				 "menu, the search or Browse) to fly to it and follow it.");
		ImGui::End();
	}
} // namespace SV
