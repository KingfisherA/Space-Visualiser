// The settings drawer: how the scene looks, in tabs, sliding in from the right
#include "SV/Application/Application.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include <imgui.h>

#include "SV/Application/ApplicationInternal.hpp"
#include "SV/Graphics/DisplaySettings.hpp"
#include "SV/UI/Icons.hpp"
#include "SV/UI/Theme.hpp"
#include "SV/UI/Widgets.hpp"
#include "SV/Universe/Planet.hpp"
#include "SV/Universe/PlanetarySystem.hpp"
#include "SV/Universe/SmallBodies.hpp"
#include "SV/Universe/Star.hpp"

namespace SV
{
	namespace
	{
		// A button that resets a tab's settings
		bool ResetButton()
		{
			ImGui::Spacing();
			ImGui::Separator();
			ImGui::Spacing();
			return UI::PillButton(ICON_RESET, "Reset to defaults");
		}

		// A fold for rarely changed settings
		bool Advanced()
		{
			ImGui::Spacing();
			ImGui::PushStyleColor(ImGuiCol_Text, UI::Colours::TEXT_DIM);
			const bool open = ImGui::TreeNodeEx("Advanced", ImGuiTreeNodeFlags_SpanAvailWidth);
			ImGui::PopStyleColor();
			return open;
		}
	} // namespace

	void Application::RenderSettingsDrawer()
	{
		settingsSlide = UI::Approach(settingsSlide, showSettings ? 1.0f : 0.0f, 16.0f);
		if (settingsSlide <= 0.0f)
			return;

		// The right of the window, under the top bar, sliding in
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		const ImGuiStyle& style = ImGui::GetStyle();
		const float margin = GetHudMargin();
		const float width = SETTINGS_DRAWER_WIDTH * ImGui::GetFontSize();
		const float top =
			2.0f * margin + ImGui::GetFrameHeight() + 2.0f * style.WindowPadding.y;
		const float eased = 1.0f - (1.0f - settingsSlide) * (1.0f - settingsSlide);
		// Down to the bottom, or to above the time bar where it would reach under it
		float bottom = viewport->WorkSize.y - margin;
		if (0.5f * (viewport->WorkSize.x + timeBarWidth) >
			viewport->WorkSize.x - margin - width)
			bottom -= timeBarHeight + margin;
		ImGui::SetNextWindowSize(ImVec2(width, std::max(bottom - top, width * 0.5f)));
		if (!UI::BeginHud("##Settings",
						  ImVec2(viewport->WorkSize.x - margin + (1.0f - eased) * (width + margin),
								 top),
						  ImVec2(1.0f, 0.0f), hudAlpha * eased, 0,
						  ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing))
		{
			UI::EndHud();
			return;
		}

		UI::PushSemiBold(UI::HEADING_FONT_SIZE);
		ImGui::TextUnformatted(ICON_SETTINGS "  Settings");
		UI::PopFont();
		ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::GetFrameHeight());
		if (UI::IconButton(ICON_CLOSE, "Close (Esc)"))
			showSettings = false;
		ImGui::Spacing();

		if (!ImGui::BeginTabBar("##SettingsTabs", ImGuiTabBarFlags_FittingPolicyShrink))
		{
			UI::EndHud();
			return;
		}
		DisplaySettings& display = GetDisplaySettings();

		if (ImGui::BeginTabItem("Display"))
		{
			ImGui::BeginChild("##Display");
			UI::SectionLabel("EXPOSURE");
			int toneMap = (int)display.toneMap;
			const char* toneMaps[] = { "Exponential", "Reinhard", "ACES", "AgX" };
			if (UI::ComboRow("Tone mapping", &toneMap, toneMaps, 4,
							 "How the scene's light is mapped to the screen. "
							 "Exponential: soft highlights (the original look). "
							 "Reinhard: gentler. ACES: filmic, with more contrast and "
							 "saturated highlights. AgX: highlights desaturate to "
							 "white, as on film."))
				display.toneMap = (ToneMapOperator)toneMap;
			UI::ToggleRow("Auto exposure", &display.autoExposure,
						  "Adapts the exposure to what you are looking at, as eyes do "
						  "(the exposure sliders then brighten or darken it). In the "
						  "solar system, to the planet you are at; elsewhere, to the "
						  "brightness of the view.");
			UI::SliderRow("Exposure", &exposure, 0.1f, 100.0f, "%.2f",
						  ImGuiSliderFlags_Logarithmic,
						  "The solar system's exposure (- and = step it)");
			UI::SectionLabel("WINDOW");
			int windowMode = (int)display.windowMode;
			const char* windowModes[] = { "Windowed", "Fullscreen" };
			if (UI::ComboRow("Display mode", &windowMode, windowModes, 2,
							 "Fullscreen covers the screen, at its own resolution "
							 "(F11, or Cmd+Ctrl+F on a Mac, switches)"))
				display.windowMode = (WindowMode)windowMode;
			{
				// The resolutions at the display's aspect ratio: fullscreen, the scene's
				// (scaled to the screen); windowed, the window's
				const bool windowed = display.windowMode == WindowMode::Windowed;
				const std::vector<Resolution> resolutions = GetResolutions(windowed);
				int& height = windowed ? display.windowedHeight : display.fullscreenHeight;
				std::vector<std::string> labels;
				int selected = -1;
				for (size_t i = 0; i < resolutions.size(); i++)
				{
					labels.push_back(resolutions[i].label);
					// (Fullscreen, 0 is the display's own: the first)
					if ((int)resolutions[i].height == height || (!windowed && height == 0 && i == 0))
						selected = (int)i;
				}
				// A window sized by hand, or a resolution this display doesn't offer
				if (selected < 0)
				{
					const DH::Dimension2D size = mWindow->GetFramebufferSize();
					labels.insert(labels.begin(),
								  windowed ? "Custom (" + std::to_string(size.x) +
												 " \xC3\x97 " + std::to_string(size.y) + ")"
										   : std::to_string(height) + " lines");
				}
				std::vector<const char*> items;
				for (const std::string& label : labels)
					items.push_back(label.c_str());
				const int offset = selected < 0 ? 1 : 0;
				int item = selected < 0 ? 0 : selected;
				if (UI::ComboRow("Resolution", &item, items.data(), (int)items.size(),
								 windowed
									 ? "Resizes the window to this many pixels, at your "
									   "display's aspect ratio. The scene is rendered at "
									   "the window's full resolution."
									 : "The resolution the scene is rendered at, scaled "
									   "up to fill the screen (the interface stays "
									   "sharp). Lower resolutions are faster, black "
									   "holes, nebulae and galaxies' glow too (see "
									   "Volumetric quality).") &&
					item - offset >= 0)
				{
					const Resolution& resolution = resolutions[item - offset];
					height = !windowed && item - offset == 0 ? 0 : (int)resolution.height;
					if (windowed)
						windowResizeRequested = true;
				}
			}
			int volumetricQuality = (int)display.volumetricQuality;
			const char* volumetricQualities[] = { "Low", "Medium", "High", "Ultra",
												  "Maximum" };
			if (UI::ComboRow(
					"Volumetric quality", &volumetricQuality, volumetricQualities,
					(int)VolumetricQuality::Count,
					"How finely black holes, pulsars, nebulae and galaxies' glow are "
					"ray-marched, in proportion to the resolution. High: as many "
					"pixels as your display has points (half each way on a Retina "
					"display). Low and Medium are faster and softer; Ultra and "
					"Maximum are sharper but much slower (Maximum ray-marches every "
					"pixel, four times High's work on a Retina display). With "
					"Adaptive quality on, this is the most they are drawn at."))
				display.volumetricQuality = (VolumetricQuality)volumetricQuality;
			UI::ToggleRow("Adaptive quality", &display.adaptiveQuality,
						  "Lowers the ray-marched scenes' resolution while frames take "
						  "longer than the display's refresh (or the frame rate cap), "
						  "and raises it again when there is time to spare");
			UI::SectionLabel("FRAME RATE");
			UI::ToggleRow("V-sync", &display.vsync,
						  "Waits for the display's refresh to show each frame. Off, "
						  "frames show as soon as they are drawn (which may tear on "
						  "some systems).");
			constexpr int FRAME_RATE_CAPS[] = { 0, 30, 60, 90, 120 };
			const char* frameRateCaps[] = { "None", "30", "60", "90", "120" };
			int capItem = 0;
			for (int i = 0; i < IM_ARRAYSIZE(FRAME_RATE_CAPS); i++)
				if (FRAME_RATE_CAPS[i] == display.frameRateCap)
					capItem = i;
			if (UI::ComboRow("Frame rate cap", &capItem, frameRateCaps,
							 IM_ARRAYSIZE(frameRateCaps),
							 "The most frames a second to draw, to save power"))
				display.frameRateCap = FRAME_RATE_CAPS[capItem];
			UI::ToggleRow("Battery saver", &display.batterySaver,
						  "At most 30 frames a second, and volumetric quality Low at most");
			UI::ToggleRow("Slow down when idle", &display.idleThrottle,
						  "At most 30 frames a second while time is paused and nothing "
						  "has moved for a few seconds");
			UI::SectionLabel("INTERFACE");
			UI::ToggleRow("Fade when idle", &idleFade,
						  "Fades the interface while the mouse is still, to see the "
						  "scene (H hides it altogether)");
			if (ResetButton())
				ResetSettings({ "toneMap", "autoExposure", "display.windowMode",
								"display.fullscreenHeight", "display.volumetricQuality",
								"display.adaptiveQuality", "display.vsync",
								"display.frameRateCap", "display.batterySaver",
								"display.idleThrottle",
								"exposure", "ui.idleFade" });
			ImGui::EndChild();
			ImGui::EndTabItem();
		}

		if (ImGui::BeginTabItem("Sun & stars"))
		{
			ImGui::BeginChild("##Stars");
			UI::SectionLabel("STARS' SURFACES");
			int surfaceView = (int)starRenderer->surfaceView;
			const char* surfaceViews[] = { "Visible light", "Extreme ultraviolet",
										   "Stylised", "Helium (30.4 nm)" };
			if (UI::ComboRow(
					"Seen in", &surfaceView, surfaceViews, 4,
					"Visible light: the photosphere as through a solar filter, darker "
					"and redder towards the limb, with sunspots, faculae and "
					"granulation (zoom in close to see the granules).\n"
					"Extreme ultraviolet: the hot, glowing chromosphere and corona "
					"above it, as SDO sees them.\n"
					"Stylised: a cinematic take on a star, coloured by its temperature "
					"(the Sun is white), with its corona as a total eclipse shows it.\n"
					"Helium (30.4 nm): the chromosphere as SOHO images it in ionised "
					"helium's light, in orange false colour.\n"
					"Every star close up (the catalogue's as you approach them) is "
					"drawn this way."))
				starRenderer->surfaceView = (StarSurfaceView)surfaceView;
			if (starRenderer->surfaceView == StarSurfaceView::VisibleLight)
				UI::SliderRow("Sunspots", &starRenderer->sunspots, 0.0f, 1.5f);
			UI::SliderRow(starRenderer->surfaceView == StarSurfaceView::Helium
							  ? "Prominences"
							  : "H-alpha",
						  &starRenderer->hydrogenEmission, 0.0f, 4.0f, "%.2f", 0,
						  "The glow of hydrogen (and helium) in the chromosphere and "
						  "prominences over the limb");
			if (starRenderer->surfaceView != StarSurfaceView::Stylised)
				UI::SliderRow("Solar flares", &starRenderer->solarFlares, 0.0f, 2.0f,
							  "%.2f", 0,
							  "Brightness of the flares on the Sun's surface and in the "
							  "loops over its limb (0 for none)");
			UI::SectionLabel("GLARE");
			UI::SliderRow("Lens flare", &starRenderer->flareIntensity, 0.0f, 2.0f,
						  "%.2f", 0,
						  "The glare and lens flare of the Sun, and of other stars as "
						  "the camera nears them, while they are small on screen (0 "
						  "for none)");
			if (ResetButton())
				ResetSettings({ "stars.surfaceView", "stars.sunspots",
								"stars.hydrogenEmission", "stars.solarFlares",
								"stars.flareIntensity" });
			ImGui::EndChild();
			ImGui::EndTabItem();
		}

		if (ImGui::BeginTabItem("Planets"))
		{
			ImGui::BeginChild("##Planets");
			UI::SectionLabel("PLANETS");
			UI::SliderRow("Glow", &sceneBloom, 0.0f, 1.0f, "%.2f", 0,
						  "The glow around the brightest light (the Sun, its glint on "
						  "Earth's seas), as scattered in a camera's lens");
			UI::SliderRow("Aurorae", &auroraBrightness, 0.0f, 5.0f, "%.2f", 0,
						  "The brightness of the aurorae of Earth and the giant planets "
						  "(0 for none): ovals around their magnetic poles, on their "
						  "night sides. Exaggerated: real aurorae are far too faint to "
						  "see from space next to a sunlit planet.");
			UI::SectionLabel("JUPITER");
			UI::ToggleRow("Moving clouds", &planetRenderer->proceduralJupiter,
						  "Draws Jupiter with simulated clouds, not Cassini's map:\n"
						  "the Great Red Spot turns, and storms drift and merge.\n"
						  "Uses more graphics memory, most at a Volumetric\n"
						  "quality of High or above.");
			ImGui::BeginDisabled(!planetRenderer->proceduralJupiter);
			UI::SliderRow("Cloud speed", &planetRenderer->jupiterCloudSpeed, 0.0f, 10.0f,
						  "%.1f", 0,
						  "How fast Jupiter's clouds move, whatever the speed\n"
						  "of time (0 stops them)");
			ImGui::EndDisabled();
			UI::SectionLabel("SMALL BODIES");
			if (smallBodyRenderer != nullptr)
			{
				ImGui::BeginDisabled(!showSmallBodies);
				UI::SliderRow("Asteroids", &smallBodyRenderer->brightness, 0.05f, 20.0f,
							  "%.2f", ImGuiSliderFlags_Logarithmic,
							  "The brightness of the asteroids and trans-Neptunian "
							  "objects (B shows or hides them)");
				ImGui::EndDisabled();
			}
			ImGui::BeginDisabled(!showCometTails);
			UI::SliderRow("Comets", &cometRenderer->brightness, 0.05f, 20.0f, "%.2f",
						  ImGuiSliderFlags_Logarithmic,
						  "The brightness of the comets' comae and tails (T shows or "
						  "hides them)");
			ImGui::EndDisabled();
			if (Advanced())
			{
				UI::SliderRow("Faint rings", &planetRenderer->diffuseRingGain, 0.0f,
							  3000.0f, "%.0f", ImGuiSliderFlags_Logarithmic,
							  "How much the faint, dusty rings of Jupiter, Uranus and "
							  "Neptune are brightened (they are far too faint to see as "
							  "they are)");
				ImGui::TreePop();
			}
			if (ResetButton())
				ResetSettings({ "sceneBloom", "auroraBrightness", "asteroidBrightness", "cometGlow",
								"faintRingGain", "planets.proceduralJupiter",
								"planets.jupiterCloudSpeed" });
			ImGui::EndChild();
			ImGui::EndTabItem();
		}

		if (ImGui::BeginTabItem("Sky"))
		{
			ImGui::BeginChild("##Sky");
			RenderSkyLayers();
			if (universeRenderer != nullptr)
			{
				UniverseRenderer& universe = *universeRenderer;
				ImGui::BeginDisabled(!showUniverse);
				UI::SectionLabel("BRIGHTNESS");
				UI::SliderRow("Exposure", &universe.exposure, 0.5f, 200.0f, "%.1f",
							  ImGuiSliderFlags_Logarithmic,
							  "The exposure of the universe outside the solar system");
				UI::SliderRow("Stars", &universe.starBrightness, 0.05f, 20.0f, "%.2f",
							  ImGuiSliderFlags_Logarithmic);
				UI::SliderRow("Milky Way", &universe.milkyWayBrightness, 0.05f, 10.0f,
							  "%.2f", ImGuiSliderFlags_Logarithmic);
				UI::SliderRow("Galaxies", &universe.galaxyBrightness, 0.05f, 20.0f,
							  "%.2f", ImGuiSliderFlags_Logarithmic);
				UI::SliderRow("Nebulae", &universe.nebulaBrightness, 0.05f, 20.0f,
							  "%.2f", ImGuiSliderFlags_Logarithmic);
				UI::SliderRow("Clusters", &universe.clusterBrightness, 0.05f, 20.0f,
							  "%.2f", ImGuiSliderFlags_Logarithmic);
				UI::SliderRow("Bloom", &universe.bloom, 0.0f, 2.0f, "%.2f", 0,
							  "The glow around the brightest stars and galaxies, as "
							  "scattered in a camera's lens");
				UI::ToggleRow("Zoom gain", &universe.zoomGain,
							  "Raises the light of distant stars and galaxies as the "
							  "camera zooms out past them, so they still show (as a "
							  "camera's exposure would)");
				if (Advanced())
				{
					UI::SliderRow("Milky Way here", &universe.solarSystemMilkyWay, 0.005f,
								  1.0f, "%.3f", ImGuiSliderFlags_Logarithmic,
								  "Dims the Milky Way's glow near the Sun, fading back to "
								  "its full brightness as you leave the solar system");
					UI::SliderRow("Markers", &universe.markerBrightness, 0.0f, 5.0f,
								  "%.2f", 0,
								  "The brightness of the markers for pulsars, neutron "
								  "stars and black holes (which give out next to no light "
								  "that could be seen), and for distant nebulae");
					ImGui::TreePop();
				}
				ImGui::EndDisabled();
				if (ResetButton())
					ResetSettings({ "universe.stars", "universe.milkyWay",
									"universe.galaxies", "universe.nebulae",
									"universe.neutronStars", "universe.blackHoles",
									"universe.clusters", "universe.exoplanets",
									"universe.zoomGain", "universe.exposure",
									"universe.starBrightness", "universe.milkyWayBrightness",
									"universe.solarSystemMilkyWay", "universe.galaxyBrightness",
									"universe.nebulaBrightness", "universe.clusterBrightness",
									"universe.markers", "universe.bloom", "showUniverse" });
				if (catalogue != nullptr)
				{
					ImGui::Spacing();
					if (ImGui::TreeNode("The catalogues"))
					{
						for (const std::string& line : catalogue->report)
						{
							ImGui::Bullet();
							UI::Hint(line.c_str());
						}
						ImGui::TreePop();
					}
				}
			}
			ImGui::EndChild();
			ImGui::EndTabItem();
		}
		ImGui::EndTabBar();
		UI::EndHud();
	}
} // namespace SV
